# Reference interpreter VM

`include/ccamr/vm.hpp` (with `include/ccamr/callframe.hpp`) is the reference
executor for verified bytecode (`docs/bytecode.md`). It is a correctness oracle,
not a sandbox, not a VMWeave-generated VM and not a native backend.

Entry points:

```cpp
class VM {
 public:
  explicit VM(Limits = {});
  Value execute(const Program&);              // owns a temporary State
  Value execute(State&, const Program&);
  ExecResult execute_retained(const Program&);            // owns State+program
  ExecResult execute_retained(State&, const Program&);    // borrows State
};
Value run(std::string_view source, Limits = {});      // compile + verify + execute
Value state_execute(State&, const Program&);          // frozen seam
Value coroutine_resume(State&, const Value& thread, const Value* args, std::size_t n);
Value coroutine_yield(State&, const Value* values, std::size_t n);

class ExecResult;                                     // owning result handle
ExecResult run_retained(std::string_view source, Limits = {});
ExecResult run_retained(std::string_view source, StateOptions);
ExecResult run_retained(State&, std::string_view source);
ExecResult state_execute_retained(State&, const Program&);
```

`Value run`/`VM::execute`/`state_execute` keep the frozen `Value` return type.
A `Machine` owns the only `GcHeap` of one execution, so those entry points can
transport only self-owning values (nil/boolean/integer/float/string); an object
result decays to nil rather than exposing an `Object*` that dangles when the
machine dies. `ExecResult` is the honest alternative:

```cpp
ExecResult r = run_retained("local t = {1, 2, 3}; return t");
const Value& v = r.value();      // table
Value two = r.get(Value(std::int64_t{2}));   // raw table read through the handle
ExecResult f = run_retained("local n = 0; return function(x) n = n + x; return n end");
Value five = f.call({Value(std::int64_t{5})});   // call the retained closure
```

The handle owns a `shared_ptr<Machine>`, roots the retained value in the
machine's collector, and only dies after the machine and heap. `run_retained`
(self-contained) owns a private `State` and a copy of the compiled program;
`run_retained(State&, ...)`, `VM::execute_retained(State&, ...)` and
`state_execute_retained` own the program copy but borrow the caller's `State`,
which must outlive every handle referring to it. `call()` keeps the original
value callable and roots the first result of the latest call
(`last_call_result()`); `ExecResult` is movable, not copyable. The embedding
and C surfaces intentionally keep the decaying transport (see
`docs/embedding.md`) until an owned handle API is designed there.

`execute` calls `verify(program, limits)` before doing any work; a malformed
program raises `ErrorCategory::internal` and nothing is executed.

## Frames and values

* Every activation has a fixed slot file `Value slots[Prototype::num_slots]`.
  There is no operand stack; `CALL` arguments and results are contiguous slots.
* `slots[0..num_params-1]` receive the call arguments. Missing arguments are
  nil. For a variadic prototype the remaining arguments are stored in the
  frame's vararg vector; `VARARG` copies them.
* Captured locals become **shared upvalue cells**. `CLOSURE` captures a parent
  slot with `frame.capture(n)`: the first capture creates a cell holding the
  slot's current value, later captures reuse it. While a slot is open, writes
  are mirrored into the cell and reads prefer the cell. `CLOSE n`, a `TBC`
  unwind or frame return detach slots `>= n` from their cells; the cell keeps
  the last value and every closure that captured it keeps sharing it.
* Ordinary `CALL` pushes a frame on the interpreter's own frame vector. `RETURN`
  pops it. Tail calls (`TAILCALL`) pop the current frame and reuse the frame
  budget, so tail recursion does not grow the C++ stack. Metamethod and native
  re-entry uses `call_captured`, bounded by `Limits::stack`.
* Every frame registers its slot, vararg, closure and open-list values as GC
  roots in the machine's `GcHeap` (`gc.hpp`); cells are registered when created.
  The globals table and the VM handle are rooted for the machine's lifetime.
  Stores into tables call `GcHeap::write_barrier`.
* `SAFEPOINT` calls `GcHeap::safepoint()`; it never runs finalizers itself.

## Open multi-result lists

`CALL`/`VARARG` with a `kOpen` result count store their full result vector in
`frame.open_values` and set `frame.open_base = a`. The verifier guarantees that
the *next* instruction consumes the list. Consumers:

| consumer | behaviour |
| --- | --- |
| `CALL`/`METHOD`/`TAILCALL` with `aux=kOpen` | forwarded as the complete argument list |
| `RETURN` with `b=kOpen` | forwarded as the caller's results |
| `SETLIST` with `aux=kOpen` | appended to the table from index 1 |
| `YIELD` with `b=kOpen` | yielded |

A fixed result count `c=N` writes exactly `N` slots, padding with nil and
discarding extras; `c=0` discards. A fixed `RETURN b=N` returns `N` slots.
`run`/`execute` return the *first* result of the chunk (or nil); other results
are observable only through Lua-level consumers.

## Opcode semantics

Operands are `a,b,c,d,aux` as in `docs/bytecode.md`. All register, constant,
prototype, upvalue, safepoint and jump operands are re-checked in the executor
(defence in depth); a violation raises a runtime error instead of reading out of
bounds.

| opcode | executor semantics |
| --- | --- |
| `NOP` | nothing |
| `LOADK a,b` | `slots[a] = constants[b]` |
| `LOADNIL a` | `slots[a] = nil` |
| `LOADBOOL a,b` | `slots[a] = (b != 0)`, `b` must be 0/1 |
| `MOVE a,b` | `slots[a] = slots[b]` |
| `VARARG a,b` | copy varargs to `slots[a..]`; `b=kOpen` sets the open list at `a`. Rejected when the prototype is not variadic |
| arithmetic/bitwise | `metamethod_arith` (`value.hpp` raw rules, then `MetaEvent`) |
| `CONCAT` | `metamethod_concat` |
| `LEN` | `metamethod_len` (strings first, then `__len`) |
| `UNM`/`BNOT` | unary `metamethod_arith`; metamethods receive the operand twice |
| `NOT a,b` | `slots[a] = not slots[b].truthy()` |
| `EQ/NE` | `metamethod_equal`, negated for `NE` |
| `LT/LE` | `metamethod_less`/`metamethod_less_equal` |
| `GT/GE` | the same with swapped operands (Lua's operand order) |
| `NEWTABLE a` | allocate an empty table in the machine heap |
| `GETTABLE a,b,c` | `slots[a] = slots[b][slots[c]]`, `__index`-capable |
| `GETFIELD a,b,c` | key is `constants[c]`; `__index`-capable |
| `GETINDEX a,b,c` | key is `constants[c]` (an integer constant) |
| `GET*RAW` | raw `Table::raw_get`; a non-table raises "attempt to index" |
| `SETTABLE a,b,c` | `slots[a][slots[b]] = slots[c]`, `__newindex`-capable |
| `SETFIELD/SETINDEX` | key is `constants[b]`, value `slots[c]` |
| `SET*RAW` | raw store plus a GC write barrier |
| `SETLIST a,b,aux` | store the fixed/open values into the table at indices 1..n; see divergence below |
| `CALL a,b,c,aux` | call `slots[b]` with `slots[b+1..b+aux-1]` (or the open list); results per `c` |
| `TAILCALL b,aux` | close the frame, pop it, call in its place with the same result sink |
| `CLOSURE a,b` | allocate a function object; capture cells per `Prototype::upvalues` |
| `GETUPVAL a,b` / `SETUPVAL a,b` | read/write the shared cell |
| `CLOSE a` | run `__close` for `TBC` slots `>= a` in reverse, then close upvalues `>= a` |
| `TBC a` | mark slot `a` to-be-closed (idempotent) |
| `ERROR a` | raise `slots[a]` (string form, else its type) as a runtime error |
| `YIELD a,b` | advance pc past the instruction and throw `YieldSignal` with the values |
| `SAFEPOINT a` | validate the safepoint index, then `GcHeap::safepoint()` |
| `JMP a` | absolute jump |
| `BRANCH a,b,c` | jump to `b` when `slots[a]` is truthy, otherwise `c` |
| `RETURN a,b` | collect results, close the frame, deliver to the caller sink |
| `METHOD a,b,c,d,aux` | resolve `constants[d]` on `slots[b]`, pass the receiver first |
| `MM/MMUN` | look up the encoded `ccamr_mm_event` on the operands and call it |
| `GETMETATABLE a,b` | raw metatable into `slots[a]` |
| `SETMETATABLE a,b` | raw metatable assignment; rejects non-table metatables |
| `RESUME a,b,c,aux` | `coroutine_resume` with `slots[b+1..]`; result per `c` |

Unknown opcodes and invalid operands raise `ErrorCategory::runtime`; they cannot
reach the executor from a verified program, but are checked anyway.

## Errors, traces and protected calls

* Runtime failures throw `ccamr::Error` with `ErrorCategory::runtime`, the
  failing instruction's `Span`, and the chunk source name when known. Messages
  are prefixed `source:line: ` when `Program::source_name` is non-empty.
* `execute_program` attaches one `TraceEntry` per active frame (innermost first)
  if the propagating error has no trace yet. Native errors keep their own span.
* Limits (`Limits::instructions`, `Limits::stack`, `Limits::locals`) raise
  `ErrorCategory::limit`. The instruction budget is cumulative across nested
  frames within one thread, but each coroutine (and the main chunk) has its own
  counter; see the coroutine section.
* `state_execute`, `embed.hpp`'s `run_protected` and the `NativeFn` adapters are
  the host protected-call seams. `stdlib::coroutine::resume` reaches the VM's
  multi-result seam and returns `false, error` (or `false, message` for host
  failures) for a failed coroutine.

### Lua protected calls (`pcall`/`xpcall`)

`pcall` and `xpcall` are **VM seams**, not library wrappers: the machine
registers them (`__ccamr`-free globals plus a `NativeMultiFn` entry) and
implements them with `Machine::protected_call`, an unwind point that catches
every failure a Lua call can produce, restores the interpreter to its entry
state, and returns the error as a *Lua value*:

```cpp
struct ProtectedCallOutcome { bool ok; std::vector<Value> results; Value error; };
ProtectedCallOutcome Machine::protected_call(const Value& fn, std::vector<Value> args, Span);
Value Machine::lua_error_value(const LuaError&);   // applies error's level
```

* `pcall(f, ...)` returns `true` followed by every result of `f(...)`, or
  `false, err` where `err` is the exact raised value: string, table, nil,
  number, boolean, userdata, ... . `error(value)` and `assert(cond, value)`
  throw `ccamr::LuaError`, which carries that value (`Error::what()` is only a
  textual rendering for host diagnostics).
* `xpcall(f, handler, ...)` is `pcall` plus a call to `handler(err)` on failure.
  The first handler result is returned; if the handler itself fails the result is
  exactly `false, "error in error handling"` and no recursive handler is
  invoked. A non-function handler is an argument error, not a protected
  failure. Lua 5.4 refuses a yield inside the handler (`error in error
  handling`); this implementation treats the handler as an ordinary resumable
  call (documented divergence, covered by `tests/pcall_yield_test.cpp`).
* `error(value, level)`: only **string** values get a position prefix; every
  other value passes through untouched at every level. Level `0` (and any
  negative level) adds nothing, level `1` prefixes the position of the `error`
  call, level `2` the call site of its caller, and so on. The prefix is
  `chunk_id(Program::source_name):line: `, where `chunk_id` implements Lua's
  `luaO_chunkid`: a leading `@` is a file name, a leading `=` is verbatim, and
  anything else is literal source text rendered (and truncated) as
  `[string "..."]`. A chunk compiled from a string without an explicit name
  defaults to `=ccamr`, so `run("...")` positions read `ccamr:2: message`;
  `run_named(source, "@file.lua")` or `compile(source, name)` selects another
  id. A native (C) call boundary occupies a level with no source, and a level
  beyond the outermost chunk has no source: both yield the message without a
  prefix, exactly as Lua 5.4 does. Levels 0/1/2/9 are covered in
  `tests/pcall_test.cpp` and the chunk-id rendering plus byte-identical
  differential output in `tests/error_position_test.cpp`.
* Failure classes converted to Lua values: `LuaError`, runtime `Error`
  (including argument errors from natives and metamethods, with a position
  prefix added once), `StateError` (`unsupported` capability denials,
  `limit`, `invalid_argument`, `out_of_memory`), a thrown `std::exception`, and
  a `std::bad_alloc` (reported as `"out of memory"`). A caught error is **not**
  recorded in `State`'s error slot: `pcall` succeeding is not a state failure.
* Restoration: `protected_call` records the frame count and drops every frame
  pushed by the failed call, releasing its slot/vararg/closure/open-list GC root
  ranges, and restores the native nesting depth, pending result sink/delivery
  flag and active-coroutine pointer. 400 consecutive failing protected calls in
  `tests/pcall_test.cpp` prove the frame stack does not grow.
* Budgets are **not refilled**: `Limits::instructions` and the GC budgets are
  cumulative for one machine execution. A budget error inside `pcall` is a
  catchable Lua string, but the very next instruction re-raises it, so a script
  cannot recover from an exhausted instruction budget (Lua has no such budget).
* Not catchable by construction: lexer/parser/IR/bytecode/verification errors
  (they fail before a program runs), errors while constructing the `Machine`,
  and fatal host failures (a C++ `std::terminate`, an inaccessible stack or a
  hardware fault). `std::bad_alloc` is converted to `"out of memory"` when the
  error value can still be allocated; otherwise the host unwinds normally.
* Yields inside a Lua protected **body** are resumable: the seam records the
  frame base and pending sink in a `ProtectedFrame`, a yield suspends without
  dropping it, and later resumes complete the body, its `pcall`/`xpcall` result
  and any outer protection in order. A protected body that is itself native
  (`pcall(coroutine.yield, ...)`) delivers its resume values as the pcall
  results. `tests/pcall_yield_test.cpp` covers both shapes.
* To-be-closed variables **are** unwound by this seam: `unwind_to` runs the
  pending handlers of every dropped frame in reverse order and a failing
  handler replaces the error value. `tests/close_unwind_test.cpp` covers the
  ordering and replacement. The remaining gap is scope-exit lowering for
  `break`/`goto` out of an inner block, which does not emit `CLOSE`.

## Coroutines

`ThreadObject::coroutine` points at an interpreter `CoroutineState` owned by the
machine that created it; a thread value alone is not executable (the closure and
its upvalues belong to that machine). The main thread is also a real
`ThreadObject`, recorded in `Machine::main_coroutine_`, so `coroutine.running`,
`coroutine.status` and `coroutine.close` can describe it. The standard library
reaches the VM through per-state seams (`__ccamr.coroutine.create|status|
running|close|isyieldable|wrap`), and the full-result operations additionally
through multi-result seams (`__ccamr.coroutine.resume|running|close`). A bare
`State` with no VM has no seams, so every coroutine operation raises
`ErrorKind::unsupported`; argument errors are raised only once a seam exists,
matching Lua 5.4 (`bad argument #1 ... thread expected`).

Suspension is a state transition, not a host stack switch:

1. A native call to `coroutine.yield` throws `YieldSignal`; the `CALL` that
   invoked it records its result sink and advances the caller's pc.
2. The resume boundary moves every frame above it into
   `CoroutineState::suspended`; the outer frame stack is left untouched and the
   frame GC root ranges stay registered.
3. The next resume restores those frames, delivers the resume arguments into
   the recorded sink (so `local x, y = coroutine.yield()` observes both) and
   continues. On the first resume the arguments are the function parameters.
4. `YIELD` itself has no destination operand in format 1: resume values for a
   bare `YIELD` instruction are ignored (the native `coroutine.yield` path is
   what source programs use).

### Result protocol

* `coroutine.resume(co, ...)` returns `true` followed by **every** value the
  coroutine yielded or returned, or `false, error` when it failed. A `nil`
  yielded value is observable (`#` of the adjusted list follows Lua's `#`, so
  tests use explicit assignments for nil positions).
* The arguments of each resume become the results of the suspended
  `coroutine.yield`; after the body finishes, its `return` list is the last
  resume result.
* `coroutine.wrap(f)` returns a function value whose calls resume the hidden
  thread with all arguments and return all results. Failures are rethrown to
  the caller without an `ok` boolean; a `LuaError` keeps its exact value
  (table, nil, number...), while host/VM `Error`s become Lua string errors.
  Calling the wrapper after the coroutine died raises
  `cannot resume dead coroutine`. `wrap` accepts only a function value
  (Lua's `function expected`), not a callable table or thread.

### Status, running and isyieldable

* `coroutine.status(co)` is exactly one of `suspended`, `running`, `normal`,
  `dead`. `normal` means the coroutine has resumed another coroutine and is
  waiting for it; the main thread is `running` while no coroutine runs and
  `normal` while a coroutine runs.
* `coroutine.running()` returns the running thread and the boolean `is_main`
  (main thread = `true`), including in the outermost chunk.
* `coroutine.isyieldable()` is true only inside a coroutine; a Lua body
  protected by `pcall`/`xpcall` stays yieldable because the seam is resumable.
  It is false in the main thread and after the coroutine has returned.

### Close

`coroutine.close(co)` returns `true` or `false, error`:

* suspended (started or not): runs pending `__close` handlers from the
  innermost suspended frame outward (reverse order), releases the stack roots
  and function reference, and leaves the thread `dead`;
* dead without an error: returns `true`;
* dead because of an unhandled error: returns `false, error` with the exact
  original error value, every time it is called;
* running or normal: raises `cannot close a running coroutine` /
  `cannot close a normal coroutine` (closing the main thread uses the same
  rule);
* if a `__close` handler fails, close returns `false, handler_error`; the
  system continues with the remaining pending handlers (matching Lua's
  unwinding), the coroutine is marked dead and all roots are released.

The close handlers run as ordinary calls from the closing thread; they cannot
suspend the coroutine being closed.

### Errors and budgets

Unhandled errors make the coroutine `dead` and preserve the exact Lua error
value for `resume` (`false, value`) and for a later `close` (`false, value`).
Before the frames are dropped, pending `__close` handlers run with that error as
their second argument. A Lua body inside `pcall`/`xpcall` is resumable: it may
yield any number of times, and the protected record survives the suspension
(`tests/pcall_yield_test.cpp`). A yield from the `xpcall` message handler is
also accepted by this implementation, whereas Lua 5.4 reports `error in error
handling` for that case (documented divergence).

Each coroutine owns its own instruction counter and its own frame budget:
`Limits::instructions` applies per coroutine (accumulated across its resumes),
and `Limits::stack` bounds the frames above the coroutine's resume base, so one
coroutine exhausting a budget does not consume its caller's budget. The main
chunk keeps a separate counter. The machine-wide `instruction_count()` remains a
diagnostic total.

### Roots and release

Every live or suspended frame registers root ranges for its slots, varargs,
closure and open result list. A suspended coroutine also roots its closure
(`CoroutineState::function`) and its thread object. On normal completion, error
death or `coroutine.close`, the suspended frames, their root ranges and the
function reference are released, so cycles reachable only from a dead coroutine
are collectable; only the small thread object (needed for `status`/`close`
observations) and the machine-owned `CoroutineState` record survive. The
`CoroutineState` itself is not a GC object and is deleted when the machine is
destroyed.

## Limits and resource policy

* `Limits::instructions` bounds executed instructions per thread/coroutine,
  `Limits::stack` bounds both frame depth and native re-entry depth for that
  thread/coroutine, and `Limits::locals` bounds the slot file (also enforced by
  `verify`).
* `GcHeap` has its own `GcLimits`; table/function/thread objects raise
  `ErrorCategory::limit` when the object or byte budget is exhausted.
* No global mutable state: all frames, cells, objects, globals and coroutine
  records belong to one `Machine`.

## Divergences and known gaps

* `SETLIST` carries the constructor's starting array index in operand `c`
  (integration fix). `c=0` is interpreted as index 1 for older tapes.
* A single unparenthesized returned call or method call lowers to `TAILCALL`
  unless a to-be-closed local is in scope (including a generic-for's closing
  value). Lua callees inherit the result sink and detach the old frame's
  upvalues; native callees keep the Lua frame visible until their results
  arrive, including after a yield.
* `debug.getinfo` is served by `Machine::debug_getinfo` through the
  `__ccamr.debug.getinfo` seam. Level 0 is the running C function, the retained
  Lua frames follow innermost first, each real C call owns one level, and a
  metamethod the interpreter invokes for a bytecode operation keeps the
  caller's level, as in Lua; `error`'s level walk uses the same numbering. A
  non-running coroutine's levels are refused rather than renumbered (its C yield
  frame is not retained). `istailcall` identifies Lua frames entered by tail call.
* The single-value `NativeFn` adapter transports one `Value`; full result
  lists use the additive `NativeMultiFn` registry. `coroutine.resume` and
  `coroutine.close` use the multi-result seams, so every yielded/returned value
  and the `false, error` pair are preserved; the old single-value entries stay
  callable for compatibility and expose the first result only.
* `pcall`/`xpcall` are a native VM seam, not IR instructions: the lowerer does
  not emit a protected-call opcode, so an optimised/coroutine path sees the same
  semantics only through the registered natives.
* `error(value, level)` walks the *live* frame chain: level 0 adds no prefix,
  level 1 is the `error` call itself, level 2 its caller, and so on. A native
  (C) boundary consumes a level without source, and a level beyond the
  outermost chunk has no source, so no prefix is added (matching Lua 5.4).
  Only string values are prefixed; tables, numbers, booleans and `nil` pass
  through untouched at every level. An `xpcall` handler may not yield in Lua
  5.4; here it may, which is the one known protected-call divergence besides
  returning every handler result (Lua keeps only the first; a handler
  returning nothing yields one `nil`).
* `pcall`/`xpcall` unwind `__close` handlers; `tests/close_unwind_test.cpp`
  covers nesting, reverse order, error replacement, a table error value and
  `coroutine.close`. `<close>` variables are closed on function return, error
  unwinding, `break`/`goto` leaving an inner block and coroutine close, but the
  test has no `break`/`goto` case yet, so that variation has no committed
  regression test.
* Operator and index metamethods use a Lua frame and a result sink, so they
  can yield without repeating the operation or losing truth-value adjustment.
  `pairs` can also suspend in `__pairs` and resumes with three iterator values.
  Native `coroutine.yield` emits its return hook when resumed, with the
  resume arguments as its returned values.
* `__close` can suspend on normal scope exit, return, and protected error
  unwinding inside a coroutine. The continuation retains the current error
  and remaining closers until resume. `coroutine.close` and error cleanup
  by `coroutine.wrap` run closers without yielding.
* Library callbacks (`string.gsub` replacement, `table.sort` comparator, a
  metamethod invoked from a native seam) run on a C++ stack frame and cannot
  suspend: a `coroutine.yield()` there is refused with the catchable
  `attempt to yield across a C-call boundary (library callback)` and the
  callback's frames are dropped before the error is raised.
* No stack traces in `tostring`. For per-thread hook delivery, count intervals
  and transfer inspection see [capabilities.md](capabilities.md#debug).
* Strings and numbers are not GC objects (see `docs/gc.md`); finalizers run only
  when a safepoint starts a collection and a metamethod host is attached.
* Coroutine suspension depth is bounded by `Limits::stack` per coroutine; a
  suspended coroutine's frames are heap owned and their root ranges are kept,
  but the `CoroutineState` record itself is not GC-visible (it is owned by the
  machine and released with it).
* A `Machine` owns the only `GcHeap` of one execution. `run()`, `VM::execute`
  and `state_execute` therefore transport only self-owning values
  (nil/boolean/integer/float/string); a table/function/userdata/thread result
  decays to nil instead of returning an `Object*` that dangles once the
  machine is destroyed. Use `run_retained`/`VM::execute_retained`/
  `state_execute_retained` (or consume the value inside the chunk) when an
  object result must stay alive. `embed.hpp` and `ccamr_c.h` still decay object
  results and document why.
* Upvalue cells created by `CLOSURE` from an open frame slot are registered as
  collector roots, so a retained closure's captured table survives a
  `collectgarbage('collect')` after the defining frame has returned.

## Verification

```sh
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/vm_test.cpp -o /tmp/vm_test && /tmp/vm_test
```

`tests/vm_test.cpp` covers existing subset behaviour, nested calls and locals,
recursive calls, upvalue sharing and `CLOSE` detachment, varargs, fixed/open
multi-result adjustment, 100000 tail calls, error spans/traces, instruction
budget enforcement, malformed-program rejection and a coroutine round trip
through the frozen seams.

`tests/pcall_yield_test.cpp` covers resumable protected bodies (one and many
yields, xpcall, yield after a caught error, nested pcall, `pcall(coroutine.yield,
...)`, status/isyieldable and a failure after a suspension).
`tests/debug_getinfo_test.cpp` covers the level and function forms, the option
letters and their field sets, Lua's argument errors, `activelines`, and the
documented limits of the thread form and of native call boundaries.

`tests/close_unwind_test.cpp` covers nested/reverse `<close>` unwinding, error
replacement, error values passed to handlers, protected calls and
`coroutine.close`.

`tests/pcall_test.cpp` covers the protected-call seam: success result lists,
string/table/nil/number error values, nesting, `error` levels 0/1/2/9 and
non-string pass-through, `xpcall` handler results/traceback/failure, natives
and metamethods, capability/locale/limit errors, frame restoration, yieldable
bodies and object-error containment. Run it with:

```sh
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/pcall_test.cpp -o /tmp/pcall_test && /tmp/pcall_test
```

`tests/coroutine_test.cpp` covers full multi-value resume/yield in both
directions, `wrap` result forwarding and error propagation, status/running
transitions including nested coroutines, `isyieldable`, `close` (dead, suspended
with `__close`, handler failure), many return values, preserved error objects,
per-coroutine instruction budgets and collection of cycles reachable only from
a dead coroutine stack. Run it with:

```sh
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/coroutine_test.cpp -o /tmp/coroutine_test && /tmp/coroutine_test
```
