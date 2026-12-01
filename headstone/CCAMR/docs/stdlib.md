# CCAMR standard library: base, math, string, utf8, table

Owner: the standard-library task (wave 2: Ada). Host libraries (`io`, `os`,
`package`, `coroutine`, `debug`) live in their own headers; `State`, `vm.hpp`
and the registry are shared. This document describes exactly what
`ccamr::stdlib` implements today, what it refuses, and why.

## Dispatch model

Every function is implemented once as

```cpp
using MultiFn = std::vector<Value> (*)(State&, std::span<const Value>, Span);
```

so Lua's multiple results are exact (`string.find` with captures,
`string.gsub` two results, `table.unpack`, `math.modf`, `utf8.len` failure).
Two native entry points reach the VM (`state.hpp`):

```cpp
using NativeFn      = Value     (*)(State&, std::span<const Value>, Span);  // frozen, one value
using NativeMultiFn = ValueList (*)(State&, std::span<const Value>, Span);  // 0..N values
```

`ValueList` is a small vector with four inline slots (spilling beyond that), so
a native can return zero, one or many values without allocating. The
`LibraryRegistry` keeps both maps (`functions`, `multi_functions`); a name with
a multi entry wins inside the VM, which is what makes
`select('#', string.find(...))`, `local a, b = math.modf(x)`, `{table.unpack(t)}`
and `return next(t)` exact for natives as well as for Lua closures. The
single-value adapter stays registered and returns the first result for
`State::find_function`, `run_protected` and the C surface. The full list is
also available through:

```cpp
std::vector<Value> ccamr::stdlib::call(State&, std::string_view name,
                                       std::span<const Value> args, Span = {});
Value ccamr::stdlib::invoke(const std::string& name,
                            const std::vector<Value>& args, Span = {});  // shim
std::size_t ccamr::stdlib::register_library(State&);  // 70 names + values
```

`invoke` keeps the scaffold's original signature working (it creates a
throw-away `State`, so host seams are unavailable there). `register_library`
adds every function to the per-state `LibraryRegistry` and the values
`_VERSION`, `math.huge`, `math.pi`, `math.maxinteger`, `math.mininteger`,
`utf8.charpattern`. Argument errors are `ccamr::Error` with Lua's wording, e.g.
`bad argument #1 to 'abs' (number expected, got string)`.

## Implemented, complete

| Area | Functions |
| --- | --- |
| base | `type`, `tostring`, `tonumber` (decimal/hex numerals and `tonumber(s, base)` for bases 2..36), `assert`, `error`, `pcall`, `xpcall` (the last two are VM-registered seams, see below), `select` (including `'#'` and negative indices), `rawequal`, `rawlen`, `rawget`, `rawset`, `next`, `pairs` (honouring `__pairs`), `ipairs` (honouring `__index`), `getmetatable`, `setmetatable` (both VM-attached only), `print` (host sink) |
| math | `abs`, `ceil`, `floor`, `fmod`, `modf`, `sqrt`, `exp`, `log` (optional base), `sin`, `cos`, `tan`, `asin`, `acos`, `atan` (optional `x`), `min`, `max`, `tointeger`, `type`, `ult`, `random`, `randomseed`, plus `huge`, `pi`, `maxinteger`, `mininteger` |
| string | `byte`, `char`, `find`, `format`, `gmatch`, `gsub`, `len`, `lower`, `match`, `pack`, `packsize`, `rep`, `reverse`, `sub`, `unpack`, `upper` |
| utf8 | `char`, `codepoint`, `codes` (strict and optional `lax`), `len`, `offset`, `charpattern` |
| table | `concat`, `insert`, `move`, `pack`, `remove`, `sort` (with or without a comparator), `unpack` |

Notes on exact behaviour:

- **Patterns** are a direct port of Lua 5.4's `lstrlib.c` matcher: `%a %c %d %g
  %l %p %s %u %w %x` and their complements, bracket classes with ranges and
  escapes, `%bxy`, `%f[set]`, `^`/`$`, `* + - ?`, capture groups, position
  captures `()`, `%1..%9` back-references, the "pattern too complex" recursion
  cap (200), and Lua's malformed-pattern errors. `%0`/`%1` in `gsub`
  replacements, `%%`, table replacements and the rule that an empty match is
  not accepted exactly where the previous match ended all match 5.4.9.
- **`string.format`** follows `lstrlib.c`'s `scanformat`: flags `-+ #0`, up to
  two width and two precision digits, `%c %d %i %o %u %x %X %e %E %f %F %g %G
  %a %A %p %q %s %%`. `%p` formats identity without invoking `__tostring`;
  values without a pointer print `(null)`. A state retains at most
  `Limits::format_string_identities` distinct short strings observed by `%p`. Floats go through the same `snprintf` conversions Lua uses,
  integers through `%lld`/`%llx` (so negative `%x` prints 64-bit two's
  complement), `%q` implements Lua's literal quoting (`1e9999`, `(0/0)`,
  `-0x0p+0`, `0x8000000000000000` for `math.mininteger`, `\ddd` controls), and
  invalid specifications produce Lua's messages (`invalid conversion '%y' to
  'format'`, `invalid conversion specification: ...`, `specifier '%q' cannot
  have modifiers`).
- **`string.pack`/`packsize`/`unpack`** implement `b B h H l L j J T i[n] I[n]
  f d n s[n] c[n] z x X < > = !n` with Lua's alignment rules (default maximum
  alignment 1), power-of-two alignment errors, 16-byte integer limit, sign and
  zero extension for sizes above 8, and the `data string too short`, `integer
  overflow`, `unsigned overflow`, `string contains zeros`, `string longer than
  given size`, `unfinished string for format 'z'` errors. Round trips are
  tested at alignments 1/2/4/8 and at little/big/native endianness.
- **`math.random`** is Lua 5.4's xoshiro256** with `I2d`/`project` (unbiased
  ranges) and `setseed`'s 16 discarded draws. Seeding and every draw match
  lua5.4.9 bit for bit; the generator state is four `int64` words in the
  state's value registry, never a global. `math.randomseed(x, y)` returns both
  seeds. `random(0)` returns a full 64-bit integer.
- `utf8` uses Lua's `utf8_decode`: strict rejects surrogates and values above
  `0x10FFFF`; lax (`true` fourth argument) allows up to `0x7FFFFFFF`.
  `utf8.len` returns `nil, position` on the first invalid byte. `offset`
  implements continuation-byte and boundary rules exactly.
- `table` algorithms use only the object model's raw primitives (below), so no
  table layout, hashing or GC policy is duplicated here.

## Iterators and the string metatable

`next`, `pairs`, `ipairs`, `string.gmatch` and `utf8.codes` return **real
function values**, so they work in a generic `for`, in a `break`, as a value
(`local f = pairs(t)`) and through a tail call:

- `next(t [, k]) -> k, v` is a raw traversal through `__ccamr.table.next`.
- `pairs(t) -> next, t, nil`, or the adjusted three results of the `__pairs`
  metamethod when one exists (`luaL_getmetafield` + a full-result call).
- `ipairs(t) -> iter, t, 0`; `iter(t, i) -> i+1, t[i+1]` and stops at the first
  nil. The read uses `lua_geti` semantics, so `__index` is honoured. Any value
  is accepted at call time (as `luaL_checkany` does); iterating a non-table
  raises `attempt to index a <type> value`.
- `string.gmatch(s, p [, init]) -> iter`; each iterator is a fresh function
  that captures heap-owned matching state and can be called without arguments.
  Pattern matching shares the matcher with `find`/`match`: captures, position captures,
  `%b`, and Lua's rule that a `^` is not an anchor for `gmatch`. A malformed
  pattern raises when iteration starts, exactly as Lua does.
- `utf8.codes(s [, lax]) -> iter, s, 0`; `iter(s, p) -> next position, code
  point`. The iterator is stateless: the control variable *is* the byte
  position. The strict default raises `invalid UTF-8 code` on a bad sequence;
  `lax = true` follows `iter_auxlax` (surrogates and values above `0x10FFFF`
  pass, `0x7FFFFFFF` is still the cap); a string starting with a continuation
  byte is rejected at call time.

Lua 5.4 installs `{ __index = string }` as the shared metatable of every string.
The VM does the same (one table, `__index` pointing at the very `string` table
that the globals expose, so the table and its functions are byte-identical), so
method syntax works: `("abc"):upper()`, `("abc"):sub(2)`, `("a"):byte()`,
`s:len()`, `("%d"):format(1)`. `getmetatable("x")` returns that table;
`setmetatable` still refuses non-tables, so it cannot replace it. Without an
attached VM there is no string metatable and `string.*` must be called
directly.

## Partial / explicit unsupported

These raise `ccamr::StateError` with `ErrorKind::unsupported` and an explicit
message; they never fake a result:

| Function | Reason |
| --- | --- |
| `pairs`, `ipairs`, `string.gmatch`, `utf8.codes` **without a VM** | an iterator is a Lua closure; no `__ccamr.native.value` seam means no function value can be produced |
| `getmetatable`, `setmetatable` **without a VM** | no `__ccamr.metamethod.metatable`/`.set` seam means no metatable storage |
| `print` | needs a host sink (see below) |
| `load`, `loadfile`, `dofile` **without a VM** | text and native Lua 5.4 binary chunks in the VM; binary input requires the host byte order, 32-bit instruction words, 64-bit integers and binary64 numbers, and passes bytecode verification and resource limits; stdin loading requires a host-supplied stream |
| `tostring`, `print`, or `string.format("%s", x)` with a **heap object** outside the VM | formatting requires the VM's object model |
| `pcall`, `xpcall` **without a VM** | catching an error needs the VM's live frame chain, stack restoration and GC roots; a plain `State` has no VM heap attached |
| `collectgarbage` except `"count"` | this header owns no collector (`gc.hpp` does); `"count"` reports real accounting in KiB |
| Numeric `math` operations on heap objects | arithmetic requires numbers; `math.type` and `math.tointeger` return nil for non-convertible inputs |

`collectgarbage("collect")` etc. are refused by the pure library rather than
pretending to collect; `collectgarbage("count")` returns
`state.account().stats().bytes_in_use / 1024`. The VM registers its own
`collectgarbage` seam (see `docs/gc.md`), so inside `run()` every collector
mode documented there is available.

## Function-valued library seams

`string.gsub` and `table.sort` accept Lua function values when a VM is
attached. The library calls back through the `__ccamr.native.call` seam
(`native_seams::kCallValue`), which runs the function on the live machine and
returns its full result list; without a VM both refuse explicitly with
`ErrorKind::unsupported`.

`string.gsub(s, pattern, replacement, n)` with a function replacement:

* the function is called with the captures, or with the whole match when the
  pattern has no captures (Lua's rule), and only its **first** result is used;
* `nil` or `false` keeps the original match, a string or number replaces it
  (numbers use Lua's number-to-string conversion), and any other type raises
  the ordinary `invalid replacement value (a <type>)` error;
* an error raised by the replacement is not swallowed: it propagates exactly
  like any other Lua error, so `pcall`/`xpcall` see it and `error` levels act
  on the live frame chain;
* the callback runs on a native C++ frame, so a `coroutine.yield()` inside it
  is refused with the catchable
  `attempt to yield across a C-call boundary` error; no
  coroutine state is corrupted and an enclosing `pcall` catches it;
* the second result is still the number of matches, including matches kept by
  returning `nil`/`false`.

`table.sort(t, comparator)` with a function comparator:

* the comparator must be a function value (`luaL_checktype` semantics). A
  table with `__call`, a number, a string, etc. is the normal
  `bad argument #2 to 'sort' (function expected, got <type>)`; Lua 5.4 does
  not honour `__call` here either;
* it must return a boolean. A non-boolean result (including no result) raises
  `invalid order function for sorting`;
* an error raised by the comparator propagates unchanged; a yield inside the
  comparator is refused exactly like a `gsub` replacement (native callback
  frame);
* the sort remains the deterministic, stable insertion sort documented below,
  so an inconsistent comparator (for example always returning `true`) produces
  a deterministic but unspecified permutation instead of Lua's unspecified
  order. Like Lua, the order it produces is not a contract;
* the comparator may call back into Lua, including `table.sort` recursively on
  a different table, bounded by `Limits::stack` and the instruction budget.

## Per-state seams (the contract with other tasks)

Optional facilities are looked up in the `State`'s `LibraryRegistry` by name.
Each is a `NativeFn`, so it takes and returns exactly one `Value`:

| Name | Signature | Needed by |
| --- | --- | --- |
| `__ccamr.host.write` | `(string) -> any` | `print` |
| `__ccamr.host.load` | `(source, chunkname, mode) -> function` | `load` |
| `__ccamr.host.loadfile` | `(filename, mode) -> function` | `loadfile`, `dofile` |
| `__ccamr.table.new` | `() -> table` | `table.pack`, `table` helpers |
| `__ccamr.table.get` | `(table, key) -> value` | `rawget`, all `table` functions |
| `__ccamr.table.set` | `(table, key, value) -> value` | `rawset`, all `table` functions |
| `__ccamr.table.len` | `(table) -> integer` border | `rawlen`, `table.concat` and friends |
| `__ccamr.table.next` | `(table, key) -> next key or nil` | `next` |
| `__ccamr.native.value` | `(name) -> function` | `pairs`, `ipairs`, `string.gmatch`, `utf8.codes` |
| `__ccamr.native.gmatch` | **multi** `(state) -> function` | `string.gmatch` with an attached VM |
| `__ccamr.debug.upvalues` | **multi** `(operation, ...) -> ...` | `debug.getupvalue`, `setupvalue`, `upvalueid`, `upvaluejoin` |
| `__ccamr.metamethod.get` | `(object, event-name) -> value` | `__pairs`, `__index` detection |
| `__ccamr.metamethod.index` | `(object, key) -> value` (`lua_geti`) | the `ipairs` iterator |
| `__ccamr.metamethod.metatable` | `(object) -> metatable` | `getmetatable` |
| `__ccamr.metamethod.set` | `(table, metatable) -> table` | `setmetatable` |
| `__ccamr.metamethod.pairs` | **multi** `(object) -> f, s, var` (0 results when absent) | `pairs` with `__pairs` |
| `__ccamr.iter.next`, `__ccamr.iter.ipairs`, `__ccamr.iter.gmatch`, `__ccamr.iter.utf8`, `__ccamr.iter.utf8lax` | **multi**, resolved through `__ccamr.native.value` | the iterators above |

The `__ccamr.*` names are declared once in `state.hpp`
(`ccamr::native_seams`), so every library header sees them regardless of
include order. The **multi** seams use `State::register_multi_function`.
`getmetatable`/`setmetatable` are registered by the VM
(they are not in `stdlib.hpp`'s name table) and therefore only exist while a VM
is attached.

A missing seam is an explicit `unsupported` error that names the seam; nothing
is silently treated as an empty table. `string.gsub`'s table replacement uses
`__ccamr.table.get` too. The seam names are documented in `stdlib.hpp` as
`detail::kTableNew` … `detail::kHostLoadFile`.

## Documented divergences from Lua 5.4

1. **Two native entry points.** `NativeFn` still transports exactly one value
   for compatibility (registry lookups, `run_protected`, the C surface); the VM
   prefers the `NativeMultiFn` entry so Lua call sites see the whole result
   list. Code that calls the single-value pointer directly gets the first
   result; use `stdlib::call` for the full list.
2. **ASCII classification, no locale.** `%a`, `%s`, `%p`, `string.upper/lower`
   and `string.format`'s `%c` use the C locale semantics deterministically;
   Lua itself is locale-sensitive here.
3. **Byte-wise string ordering** (inherited from `value.hpp`): no `strcoll`.
4. **`error`'s `level` argument is exact at the VM boundary.** String values
   are prefixed `source:line: ` for level 1 (the `error` call), level 2 (its
   caller) and so on; level 0/negative adds nothing and non-string values are
   passed through untouched at every level. A native boundary consumes a level
   without source, and a level beyond the outermost chunk has no source, so
   the message is un-prefixed (exactly Lua 5.4; `tests/pcall_test.cpp` covers
   0/1/2/9). A chunk compiled without a source name has no prefix. A plain
   `State` (no VM) only sees the rendered value, because only the VM knows the
   frame chain.
5. **Default random seed is fixed (`0, 0`)**, not time/address based, so runs
   are reproducible. Zero-argument `math.randomseed()` takes two words from
   the state's current generator and returns them as the new seed pair.
6. **`tostring`, `print`, and `string.format` with `%s` use the VM's object
   model.** They honor `__tostring` when present; `print` sends the rendered
   text to the host sink.
7. **`table.sort` is an insertion sort** (stable, deterministic) rather than
   Lua's quicksort; for a consistent comparator the distinct keys end up in
   the same order (Lua is not stable, so equal keys may be ordered differently).
   An inconsistent comparator produces a deterministic but unspecified
   permutation instead of Lua's undefined result.
8. **`utf8.charpattern` is a `Value` string** in the registry (Lua stores it in
   the library table); `utf8.charpattern` is also available from
   `ccamr::stdlib::utf8::charpattern()`.
9. `string.pack`'s `l`/`L` size is 8 (LP64 `long`); Lua uses the host `long`
   as well, so this matches on the platforms tested but is not universal.
10. **`string.gmatch` captures its state in one internal upvalue.** Its
    upvalue identity is unique per iterator; its internal representation
    is observable through `debug.getupvalue` and differs from Lua's.
11. **`pairs(non-table)` reports `bad argument #1 to 'pairs'`**, where Lua 5.4
    words it `bad argument #1 to 'for iterator'`; `ipairs` defers the error to
    the read, as Lua does.

## Tests

`tests/stdlib_test.cpp`, `tests/native_multi_test.cpp`,
`tests/stdlib_iter_test.cpp` and `tests/pcall_test.cpp` (standalone, no
framework) check:

- the multi-result ABI: `select('#', f())`, assignment lists, table-constructor
  final fields, parentheses, tail position, `return f()`, zero-value natives,
  the `ValueList` spill path, and error propagation (a throwing multi native
  surfaces as a Lua error and leaves the state usable);
- iterators end to end: `next`, `pairs`/`__pairs`, `ipairs`/`__index` and its
  first-nil stop, `string.gmatch` (captures, position captures, `%b`, empty
  pattern, `^` not anchoring, malformed pattern), `utf8.codes` (positions,
  empty string, invalid bytes, lax surrogates), empty tables, early `break`,
  and that repeated loops leave no registry/global entries behind;
- the string metatable: `("abc"):upper()`, `("abc"):sub(2)`, `("a"):byte()`,
  `s:len()`, chained method calls and `#s`;
- and, from the earlier suite:

- bit-exact formatting against lua5.4.9 output, including `%q`, `%a`, flags,
  and the invalid-specification messages;
- pattern corner cases (captures, position captures, `%b`, `%f`, anchors, empty
  matches, malformed patterns) — the same cases were diffed against lua5.4.9;
- `pack`/`unpack` round trips for every alignment 1/2/4/8 in `<`, `>` and `=`
  order, plus `packsize` values and pack error messages;
- sort determinism, comparator refusal, `move` overlap semantics, `pack`'s
  `n` field, and absent-seam errors;
- random determinism (seeded sequence equals lua5.4.9);
- argument/error-message checks for base, math, string, utf8 and table;
- protected calls end to end (`tests/pcall_test.cpp`), including arbitrary error
  values, `error` levels, handler failure, natives/metamethods and frame
  restoration.

Run with:

```sh
for t in stdlib_test native_multi_test stdlib_iter_test pcall_test coroutine_test; do
  g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
      tests/$t.cpp -o /tmp/$t && /tmp/$t || exit 1
done
```

## Protected calls (`pcall`/`xpcall`)

These are not pure library functions: `stdlib::base` has no dispatch entry for
them. The executing VM registers them (globals plus `NativeMultiFn` entries)
and implements them with `Machine::protected_call`; see `docs/vm.md` for the
seam, the frame/root restoration and the exact error-value semantics. Summary:

- `pcall(f, ...)` -> `true, f(...)` or `false, err`, where `err` is the exact
  raised Lua value (string, table, nil, number, ...).
- `xpcall(f, handler, ...)` calls `handler(err)` and returns every handler
  result; a failing handler yields exactly `false, "error in error handling"`.
- `error(value, level)` and `assert(cond, value)` raise `ccamr::LuaError`, so
  non-string error values survive to a protected-call point unchanged.
- Arguments: `pcall()` with no argument is `bad argument #1 to 'pcall' (value
  expected)`; a non-function `xpcall` handler is
  `bad argument #2 to 'xpcall' (function expected, got ...)`.
- Capability denials (`unsupported`), policy/limit failures and ordinary
  runtime errors are all converted to catchable Lua strings at the boundary.
- A Lua body inside `pcall`/`xpcall` is resumable and may yield any number of
  times; the protected record is restored across each suspension. An
  `xpcall` handler may also yield here, whereas Lua 5.4 reports
  `error in error handling` (documented divergence).
- `error(value, level)` levels 0/1/2/... are applied against the live frame
  chain, matching Lua: only string values get a `source:line: ` prefix, a
  native boundary consumes a level without source, a level past the outermost
  chunk adds no prefix, and non-string values pass through untouched. See
  `docs/vm.md` for the exact walk.
- `__close` handlers are unwound before pcall returns `false, err`; a failing
  handler replaces the error. Nested order and error replacement are covered
  by `tests/close_unwind_test.cpp`.
- The remaining `xpcall` divergence is that every handler result is returned
  (Lua keeps the first; a handler returning nothing produces one `nil`).

## Coroutines (`coroutine`)

`stdlib::coroutine` is a thin, exact adapter over VM seams (see `docs/vm.md`).
Lua 5.4 names and shapes are implemented; there is no host thread and no stack
copying.

- `create(f)` accepts a function value only and returns a suspended thread.
  `wrap(f)` returns a VM-native function value that resumes the hidden thread on
  every call, forwards all arguments and returns all results; errors propagate
  to the caller with no `ok` boolean and keep the exact Lua error value.
- `resume(co, ...)` -> `true, results...` or `false, error`. All yielded and
  returned values are preserved. Resume arguments become the results of the
  suspended `yield` (function arguments on the first resume); the final
  `return` list is the last resume result.
- `yield(...)` suspends only from inside a coroutine; from the main thread it
  raises the outside-coroutine error. It is allowed inside a Lua
  `pcall`/`xpcall` body, including multiple times, and resume values are
  delivered into the suspended call's result list
  (`tests/pcall_yield_test.cpp`).
- `status(co)` is `suspended`, `running`, `normal` or `dead`. A coroutine that
  resumed another one is `normal` while the child runs; the main thread is
  `running` only while no coroutine is running, otherwise `normal`.
  `running()` returns `thread, is_main`; `isyieldable()` is true only in a
  coroutine and not while the non-yieldable protected-call seam is active.
- `close(co)` closes a suspended coroutine, runs its pending `__close`
  handlers from the innermost frame out, releases its stack roots and marks it
  `dead`. It returns `true`, or `false, error` when the coroutine had already
  died from an error (the same exact error value every time) or a close handler
  failed. Closing a running/normal coroutine raises
  `cannot close a running coroutine` / `cannot close a normal coroutine`.
- Argument checks match Lua 5.4 (`bad argument #1 to 'status' (thread expected,
  got number)`, `function expected` for `create`/`wrap`). On a bare `State`
  without a VM the seams are absent, so the functions raise
  `ErrorKind::unsupported` rather than inventing results.
- Each coroutine has its own instruction and stack budget; a dead or closed
  coroutine no longer roots its frame cycles, so `collectgarbage` can reclaim
  them. `tests/coroutine_test.cpp` covers multi-value resume/yield, `wrap`,
  status/normal transitions, `running`/`isyieldable`, `close` with `__close`,
  large return lists, preserved error objects, per-coroutine budgets and dead
  stack collection.

## Debug upvalues

With an attached VM, `debug.getupvalue` returns a Lua closure's capture name
and value, and `debug.setupvalue` updates the shared cell. `debug.upvalueid`
returns a non-owning userdata identity when the capture exists, and
`debug.upvaluejoin` makes one Lua closure refer to the other closure's cell.
Joining changes the binding seen by active and suspended calls too. The VM's
native functions normally have no captures; `string.gmatch` is an exception.

`string.dump(f [, strip])` writes native-endian PUC Lua 5.4 chunks (4-byte
instructions, 8-byte integers and doubles) for supported Lua closures. It
serializes nested prototypes and capture descriptors, never captured values.
A truthy `strip` omits source, line tables and upvalue names. Unstripped dumps
use CCAMR instruction spans; the compiler does not retain Lua local-name ranges.
The writer handles numeric and generic loops, fixed method calls, open argument
and result lists, and raw stores to provably fresh constructor tables. It
rejects raw access outside that subset, open method calls, open-list prefixes
that a callee could mutate through captures, nonstandard numeric-loop or close
layouts, and VM-specific operations. Register, operand and nesting limits can
also prevent dumping a function.

## CCAMR extension library: `functools`

`functools` is an opt-in functional layer over raw Lua lists (integer keys
`1..n`, with a non-negative integer field `n` overriding raw length, as in
`table.pack`). It is registered by `register_standard_libraries` but never
changes base Lua behaviour.

| Area | Functions |
| --- | --- |
| mapping | `map`, `filter`, `zip`, `each` (`foreach` alias), `pmap`, `pmap_unordered` |
| folding | `lfold`, `rfold`, `reduce` |
| application | `apply`, `call`, `identity`, `const`, `compose`, `partial`, `curry` |

`map`/`filter`/`zip`/`pmap` return packed lists; `apply`/`call`/`identity`
forward every result; the folds take the first result of each step. Every
callback runs through the VM call seam (`__ccamr.native.call`), so a bare
`State` without a VM raises an explicit `unsupported` instead of silently
returning nothing.

`compose`, `partial`, `curry` and `const` cannot fabricate a Lua closure from a
pure library, so they return a **callable table**: a table whose `__call` is the
registered `functools.call` trampoline, with the recipe in fields. `type()`
therefore reports `table`, not `function` — a documented deviation.

`pmap`/`pmap_unordered` use the optional `__ccamr.csp.parallel_map` multi seam
with the frozen contract `(fn, list, workers, ordered) -> packed list`. When the
seam is absent they run the same mapping sequentially and the result is exactly
`map`'s. Real concurrency is the `csp` library's decision; this header never
touches one `State` from two threads. Work is bounded by `Limits::instructions`
(one tick per element) and `Limits::stack` for forwarded argument lists.

## CCAMR extension library: `csp`

`csp` implements Hoare CSP on top of the VM's existing coroutines: bounded
buffered/unbuffered channels, cooperative fibers, Go-like `poll`/select, and a
scheduler that drives fibers to completion. Fibers share the VM heap; a blocking
channel operation yields a private descriptor and the scheduler parks the fiber
until another fiber or a close makes it ready. There is **no OS threading** on
any path that touches the shared `State`, VM, GC or heap.

| Function | Result |
| --- | --- |
| `csp.channel([capacity])` | channel |
| `csp.send(channel, value)` | `true` \| `false, "closed"` |
| `csp.recv(channel)` | `value, ok` |
| `csp.try_send(channel, value)` | `true` \| `false` |
| `csp.try_recv(channel)` | `value, ok` |
| `csp.close(channel)` | `true` \| `false` (already closed) |
| `csp.is_closed(channel)` | boolean |
| `csp.poll(ops[, {default=true}])` | `index, ...` \| `0` |
| `csp.run(fn_or_thread, ...)` | table of per-fiber result records |
| `csp.spawn(fn, ...)` | thread (inside a fiber) |
| `csp.join(thread)` | joined fiber's results |
| `csp.yield()` | cooperative reschedule |
| `csp.status(thread)` | `"suspended"` \| `"running"` \| `"dead"` \| ... |

A poll op is `{channel=ch, op="recv"}` or `{channel=ch, op="send", value=v}`;
`op` defaults to `"recv"`. A result record is packed with `ok` and `n` fields so
nil entries in a result list are preserved and a failed fiber is
distinguishable from one whose first result is `false`. Queue sizes, fiber
counts and scheduler steps are bounded by the state's `Limits`; the scheduler
arena, runnable queue and blocked set live on the stack of one `csp.run` call
and are rooted through the attached collector. No global mutable state.

`csp` also registers the multi seam `__ccamr.csp.parallel_map(fn, list,
workers, ordered) -> packed list` used by `functools.pmap`.

## CCAMR extension libraries: `meta` and `ppx`

`meta` exposes the frontend (lexer/parser), the multi-format AST serializer, the
derived symbol table and the `{!...}` directive metadata to Lua, loads
serialized S-expressions back into runnable chunks, and hosts the in-process
procedural-macro engine and the CCAMR library search path. `ppx` is the
out-of-process half: `ppx.rewrite` validates a serialized AST, hands it to a
capability-gated host seam (absent in every consumer state), and validates what
comes back. Both use one node vocabulary (`{tag=..., children={...}}`, with
`@string` for quoted atoms) so a transform can move between the in-process and
out-of-process paths unchanged.

The serializer supports S-expressions, JSON, YAML and BSON, and the "current
program" is a canonical S-expression in the state registry under
`__ccamr.meta.program` (not a Lua table, because registry values are not GC
roots). See [`docs/meta.md`](meta.md) for the full surface, the directive
grammar and the CLI flags.

## CCAMR extension library: `typing`

`typing` constructs type terms, tests subtyping, and lets Lua code explicitly
invoke callbacks registered on named terms. See [Gradual typing](typing.md) for
the Lua API and the separate opt-in source checker.

## Not done here

- Function comparators and `gsub` replacements work only with an attached VM;
  on a bare `State` they remain explicit `unsupported` errors (there is no
  function value to call).
- Host libraries and capability policy (`stdlib_io/os/package/debug`).
- Locale-sensitive collation.
- `debug.setmetatable`, `__name` customisation and weak-table iteration.
