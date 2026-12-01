# Executable bytecode (format 1)

`include/ccamr/bytecode.hpp` is the executable layer between the verified
semantic IR (`include/ccamr/ir.hpp`) and a VM. It owns four things:

1. the opcode vocabulary (`include/ccamr/generated_opcodes.hpp`, generated from
   `amalgam8/Opcodes.am8` by Amalgam8);
2. lowering of a verified `ccamr::ir::Module` into compact per-prototype streams
   with absolute control-flow targets;
3. `Program` metadata: per-prototype constants, upvalue descriptors, slot
   lifetimes, GC safepoints, close/yield regions and a debug span table;
4. `verify(const Program&)`, the gate every executor must call before running.

This layer does **not** claim a complete Lua VM. Metamethod dispatch, calls,
coroutines, `__close` unwinding, GC and the reference interpreter live in the
VM/object layers. Unsupported operands are rejected rather than guessed.

## Container

```cpp
struct Program {
    std::uint16_t format_version = kBytecodeVersion; // 1
    std::string source_name;
    std::vector<Prototype> functions;
    std::uint32_t main = 0;
};
```

`Prototype` (named so it does not collide with the AST's `ccamr::Function`):

```cpp
struct Prototype {
    std::string name;
    std::uint32_t parent = kNoParent;   // enclosing prototype, kNoParent for main
    std::uint32_t num_params = 0;
    std::uint32_t num_slots = 1;        // virtual register file size
    std::uint32_t max_stack = 1;        // high-water mark <= num_slots
    bool vararg = false;
    std::vector<Instruction> code;
    std::vector<Value> constants;       // per-prototype, deduplicated by IR value
    std::vector<UpvalueDesc> upvalues;
    std::vector<SlotInfo> slots;        // exactly num_slots entries
    std::vector<Safepoint> safepoints;
    std::vector<Region> regions;
    std::vector<Span> spans;            // exactly code.size() entries
};
```

`Instruction` has one opcode word and five unsigned operand words:

```cpp
struct Instruction { ccamr_opcode op; std::uint32_t a,b,c,d,aux; };
```

The encoding is deliberately fixed and small (24 bytes) and contains no
pointers. Counts use `kOpen == UINT32_MAX` for "all results"; every other count,
register, constant, prototype and upvalue index is an ordinary `uint32` and is
range-checked. `kMaxOperand == INT32_MAX` bounds ordinary counts and immediates.
Floating constants keep exact IEEE bits because they are converted from
`ir::Constant` without text formatting.

`UpvalueDesc { name, source, index }`; `source` is `parent_slot` (a slot in the
enclosing prototype) or `parent_upvalue`. Loading supplies the environment as the main closure's first upvalue, if present. A Lua binary chunk can have more main upvalues (for example a dumped nested closure); those cells start at nil. A source main captures only `_ENV`.

`SlotInfo { first_pc, last_pc, parameter }` is a conservative source-order live
range: first write and last read/write. It is metadata for diagnostics and
future allocation, not the verifier's correctness mechanism. The verifier uses
definite-assignment dataflow.

`Safepoint { pc, root_first, root_count }` names a half-open slot range that is
live at `pc` for a GC. `SAFEPOINT a=<index>` selects `prototype.safepoints[a]`.

## Opcode vocabulary and operand layout

All 64 enumerators (`CCAMR_OP_NOP` .. `CCAMR_OP_FORLOOP`) are numerically
identical to `ccamr::ir::Op` (`Op::nop` .. `Op::forloop`).
`FORPREP` and `FORLOOP` were appended at 62 and 63. `CCAMR_OP_COUNT` is the
last enumerator.

| opcode | operands | stack effect / semantics |
| --- | --- | --- |
| `NOP` | - | none |
| `LOADK` | a=D, b=K | `slots[D] = constants[K]` |
| `LOADNIL` | a=D | `slots[D] = nil` |
| `LOADBOOL` | a=D, b=I | `slots[D] = (I != 0)`, `I` must be 0 or 1 |
| `MOVE` | a=D, b=R | `slots[D] = slots[R]` |
| `VARARG` | a=D, b=N | `slots[D..D+N-1] =` next varargs; `N=kOpen` sets the open list at `D` |
| `ADD`..`SHR` | a=D, b=R1, c=R2 | arithmetic / bitwise result into `D` |
| `UNM`,`LEN`,`BNOT`,`NOT` | a=D, b=R | unary result into `D` |
| `EQ`..`GE` | a=D, b=R1, c=R2 | boolean comparison into `D` |
| `NEWTABLE` | a=D, b=hint, c=hint | `slots[D] = {}` |
| `GETTABLE` | a=D, b=T, c=Kreg | `slots[D] = slots[T][slots[Kreg]]` (metamethod-capable) |
| `GETFIELD` | a=D, b=T, c=K | `slots[D] = slots[T][constants[K]]` (string key) |
| `GETINDEX` | a=D, b=T, c=K | integer-key get |
| `GETTABLERAW`/`GETFIELDRAW`/`GETINDEXRAW` | as above | raw, no metamethod |
| `SETTABLE` | a=T, b=Kreg, c=V | `slots[T][slots[Kreg]] = slots[V]` |
| `SETFIELD` | a=T, b=K, c=V | string-key store |
| `SETINDEX` | a=T, b=K, c=V | integer-key store |
| `SETTABLERAW`/`SETFIELDRAW`/`SETINDEXRAW` | as above | raw store |
| `SETLIST` | a=T, b=first, c=start, aux=N | `slots[T][start+i] = slots[b+i]` for `i<N`; `N=kOpen` consumes the open list (`start=0` means 1) |
| `CALL` | a=D, b=F, c=N, aux=argc | call `slots[F]` with `slots[F+1..F+argc]`; see call convention |
| `TAILCALL` | b=F, aux=argc | replace the frame; `argc=kOpen` consumes the open list |
| `CLOSURE` | a=D, b=P | `slots[D] =` new closure of prototype `P` |
| `GETUPVAL` | a=D, b=U | `slots[D] = upvalues[U]` |
| `SETUPVAL` | a=U, b=R | `upvalues[U] = slots[R]` |
| `CLOSE` | a=R | close upvalues and `__close` values at slots `>= R` |
| `TBC` | a=R | mark `slots[R]` to-be-closed |
| `ERROR` | a=R | raise `slots[R]`; terminator |
| `YIELD` | a=R, b=N | yield `slots[R..R+N-1]`; `N=kOpen` consumes the open list; resumes at the next instruction |
| `SAFEPOINT` | a=U | GC may run; see `prototype.safepoints[U]` |
| `JMP` | a=target, b=goto, c=live_locals | absolute pc; `b=1` marks a source `goto` |
| `BRANCH` | a=cond, b=then, c=else | truthiness branch; both targets are absolute pcs |
| `RETURN` | a=R, b=N | return `slots[R..R+N-1]`; `N=kOpen` returns fixed slots from `R` up to the open list's base, then the open list; terminator |
| `METHOD` | a=D, b=obj, c=N, d=key, aux=argc | `obj[key](obj, args...)`: `obj` is at `b`, explicit arguments at `b+1..b+aux`, the method name is `constants[d]`, and `c=N` results are written to `a..` (`c=kOpen` keeps the open list) |
| `MM` | a=D, b=R1, c=R2, aux=event | generic binary metamethod fallback |
| `MMUN` | a=D, b=R, aux=event | generic unary metamethod fallback |
| `GETMETATABLE` | a=D, b=R | raw metatable access |
| `SETMETATABLE` | a=T, b=MT | raw metatable assignment |
| `RESUME` | a=D, b=thread, c=N, aux=argc | coroutine resume; see coroutine protocol |
| `FORPREP` | a=D, b=R | coerce and prepare numeric-for state in `R..R+2`; `D` is the entry predicate |
| `FORLOOP` | a=D, b=R | advance numeric-for state in `R..R+2`; `D` is the repeat predicate |

`ccamr_mm_event` enumerates `index`, `newindex`, `call`, `concat`, `len`, `eq`,
`lt`, `le`, the arithmetic/bitwise events, `close`, `gc`, `mode`, `metatable`,
`tostring`, `pairs` and `name`. In
practice lowering emits `METHOD` for single-result method calls and nothing else
from the metatable/coroutine block (`MM`, `MMUN`, `GETMETATABLE`,
`SETMETATABLE`, `RESUME` are reachable only from a hand-written IR module, see
`docs/ir.md`). Executors must still reject unknown operands and unknown opcodes
explicitly.

The reference interpreter and VMWeave both execute `FORPREP`/`FORLOOP`.
Native scalar code generation rejects these opcodes during preflight.

## Call, vararg and multi-result convention

* Slots are a per-frame register file; there is no operand stack. "Stack
  underflow" in the verifier means reading a slot that is not assigned on every
  incoming path.
* A function's arguments arrive in slots `0 .. num_params-1`. For a call, the
  function value is in slot `b` and arguments are the contiguous slots
  `b+1 .. b+argc`.
* `CALL` with `c=N >= 0` writes exactly `N` results to `a .. a+N-1`, padding
  with `nil` or discarding extras. `c=0` discards all results. `c=kOpen` leaves
  all results in the frame's open-result list and records the base slot `a`;
  the list must be consumed by the next non-`SAFEPOINT` instruction: `RETURN`,
  `SETLIST`, `CALL`, `TAILCALL`, `VARARG` (argument list) or `YIELD`. No branch
  may cross an open list. A call may consume an open argument list and produce
  an open result list (`return select('#', f())`).
* `VARARG` with `b=N` copies `N` varargs to `a..`; `b=kOpen` produces an open
  list at `a`.
* `RETURN` with `b=kOpen` consumes the open list after any fixed prefix.
  `YIELD` with `b=kOpen` consumes the open list. With `b=N` they use
  `a..a+N-1`.
* `SETLIST` with `aux=kOpen` consumes the open list into the table starting at
  `c` (1 for the first array field); fixed `aux=N` copies `b..b+N-1`.
* `TAILCALL` passes results directly to the caller; it is a terminator and has
  no result registers.
* `METHOD` is the lowered single-result `obj:name(args)` form: `obj` is the
  receiver at `b`, `d` indexes the method-name constant, and the receiver is
  passed as the first argument to the resolved function. IR `method` maps to
  `d = <constant index of the name>`, `c = 1` (the IR opcode is a single-result
  producer) and `aux = argc`; a multi-result method call keeps the explicit
  `GETFIELD` + `CALL` sequence. `METHOD` follows the `CALL` conventions for
  `c`/`aux` (`aux=kOpen` consumes an open argument list, `c=kOpen` produces an
  open result list).

## Coroutine and yield protocol

`YIELD` suspends the current frame and hands its values to the `RESUME` caller.
On resume the frame continues at the following instruction; resume values are
not implicitly stored in a slot (a future IR extension may name a destination).
`RESUME` (a=dst, b=thread, c=nresults, aux=nargs) passes `nargs` values from
`b+1..` to the coroutine and applies the same result convention as `CALL`: fixed
results, discard (`c=0`) or open list (`c=kOpen`). A coroutine that yields while
it still has live `TBC`/close regions must unwind them before suspending; the
region table records the close ranges. Frames are explicit heap objects, not
host C stacks, so suspension is a state transition rather than stack switching.

## Regions, safepoints and debug spans

`Region { kind, begin_pc, end_pc, target_pc }` uses half-open `[begin,end)` pc
ranges. `error_region` with `target_pc == 0` means "propagate to the caller"
(format 1 has no protected-call IR construct). `close_region` marks the range
covered by a `TBC`; `yield_region` marks the resumable instruction. Region
targets for error/yield regions must be valid instruction indexes.

`SAFEPOINT` addresses a `Safepoint` entry whose `root_first..root_first+count`
range must fit the frame. The compiler installs one per IR `safepoint`.
`spans[i]` is the source span of `code[i]`; verifier diagnostics use those spans.

## Verifier rules

`void verify(const Program&, Limits = {})` throws `ccamr::Error` with category
`internal` and the instruction span on the first failure. It is a pure function
of the program and limits. It rejects:

* unsupported `format_version`, empty program, bad `main` index;
* empty prototypes, code/span table mismatch, missing final terminator;
* opcode values `>= CCAMR_OP_COUNT`;
* any register, constant, upvalue, prototype, safepoint or jump/branch target
  outside its table (including `kOpen` where an ordinary index is required);
* `LOADBOOL` immediates other than 0/1 and out-of-range `NEWTABLE` hints;
* call/return/vararg/yield/setlist ranges that overflow the slot file
  (arity violations), including argument ranges `b+1..b+argc`;
* `METHOD` names that are not a string constant, `MM`/`MMUN` event ids that are
  not `< CCAMR_MM_COUNT`, and `RESUME` with an open (`kOpen`) argument list,
  which the executor cannot read;
* control flow that falls off the end of the code;
* reads of slots that are not assigned on **every** incoming path; at joins the
  verifier intersects definite-assignment sets, so a slot assigned on only one
  branch is a rejection;
* an open result list that reaches a non-consumer, crosses a merge, or is
  consumed without a producer;
* slot-lifetime and parameter-flag table inconsistencies;
* malformed GC safepoint root ranges and region ranges;
* `Limits::instructions`, `Limits::tokens` (constants) and `Limits::locals` /
  `Limits::stack` (slot file) violations.

The verifier checks reachable instructions. Unreachable instructions are still
subject to the structural checks above (opcode, tables, final terminator) but
their dataflow is not demanded to be well-defined.

## API

```cpp
Program compile(const Chunk&, Limits = {});
Program compile(std::string_view source, Limits = {});
Program compile_module(const ir::Module&, Limits = {});
Program compile_ir_text(std::string_view canonical_ir, Limits = {});
void verify(const Program&, Limits = {});
```

`compile` runs `ir::lower`, `ir::verify_or_throw`, `compile_module` and
`verify`; it never returns an unverified `Program`. `compile_module` expects a
module that already passed `ir::verify`. `run(std::string_view, Limits)` remains
declared by the VM owner in `vm.hpp`; the VM must call `verify` before execution.

## Reproduction and tests

`include/ccamr/generated_opcodes.hpp` is generated out of tree:

```sh
cmake -S /mnt/nvme/libstone/cornerstone/Amalgam8 -B /tmp/am8 \
      -DAMALGAM8_BUILD_TESTS=OFF -DAMALGAM8_BUILD_TOOLS=ON
cmake --build /tmp/am8 --target amalgam8
mkdir -p /tmp/am8gen && cp amalgam8/Opcodes.am8 /tmp/am8gen/
(cd /tmp/am8gen && /tmp/am8/amalgam8 Opcodes.am8)
cp /tmp/am8gen/Opcodes.hpp include/ccamr/generated_opcodes.hpp
```

The checked-in header was reproduced byte-for-byte this way for this change.
`tests/bytecode_test.cpp` checks the opcode prefix parity, the IR corpus
lowering/verification, call/vararg/multi-result conventions, every verifier
rejection class and `Limits` enforcement:

```sh
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/bytecode_test.cpp -o /tmp/bytecode_test && /tmp/bytecode_test
```

Known gaps (honest): IR format 1 emits `METHOD` only (no `MM`/`MMUN`/
`GETMETATABLE`/`SETMETATABLE`/`RESUME`, `TAILCALL` or `YIELD`), exception
handlers are propagation-only, open lists cannot cross control flow, slot
lifetimes are source-order conservative (not a register allocator), and this
layer does not implement an executor. `compile_module` accepts either the raw
lowered module or an `ir::optimize`d module; both are verified by `compile` and
`tests/bytecode_test.cpp` asserts optimised/unoptimised execution parity through
the reference VM. `tests/bytecode_test.cpp` also pins the full IR/generated
opcode parity (`nop` .. `resume`), method-name typing, the metamethod-event
bound and the closed-argument rule for `RESUME`.
