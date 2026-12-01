# Semantic IR (format 1)

`include/ccamr/ir.hpp` is the target-neutral, source-annotated Lua 5.4 semantic
IR used between the parser and every backend (reference VM, bytecode, VMWeave,
native). It is self-contained: it needs `include/ccamr` plus the C++17 standard
library, and it does not include `parser.hpp` or any VM/backend header.

**IR format version: 1** (`ccamr::ir::kFormatVersion`). The binary container has
its own **serialization version 1** (`ccamr::ir::kSerializeVersion`).

## Model: explicitly numbered virtual registers

The IR is **not SSA**. The machine model is a register frame:

* Each `Proto` owns a fixed register file `0 .. num_registers-1`.
* Parameters occupy the low registers in declaration order (`self` first for a
  method); `num_params` says where the temporaries begin conceptually.
* Every named local gets one stable register for its lexical scope. Scopes are
  sequential; leaving a scope frees its registers.
* Temporaries are allocated above the current live-local high-water mark and
  are dead at the next statement boundary. Registers may be written repeatedly.
* `num_registers` is at least one even for a function with no values, so the
  `a` operand of an empty `return` is always a valid register.
* A register read is well-formed only if the verifier can prove it is assigned
  on **every** path from entry (`definite_assignment`); entry defines registers
  `0 .. num_params-1`.

No dominance/phi machinery exists, so no SSA invariants are claimed. The
verifier instead enforces bounds, terminators, reachability, the goto-scope rule
and definite assignment.

## Constants

One module pool, dense and de-duplicated by value in lowering order. Kinds:
`nil`, `boolean`, `integer` (`int64`), `floating` (`double`, exact bits) and
`string` (byte string). Constants are referenced by `uint32` index; format 1
rejects indices past the pool and field/index operands whose constant kind is
wrong.

## Instructions

Operands are `a b c` in the order below plus `aux`. All are signed 32-bit so
`-1` can mean "all results". `D` = written register, `R` = read register,
`K` = constant index, `I` = immediate, `J` = block id, `U` = upvalue index,
`P` = prototype index, `N` = result count (`-1` = open/multiple).
`t` is a table value, `k`/`v` are values. Every instruction carries a `Span`.

`op_info(op)` is the machine-readable operand-role table the verifier, the
textual parser and the optimiser use: `Role::reg_d`/`reg_r`/`reg_r2`/`reg_r3`
are virtual registers, `Role::k` is a **constant-pool index**, `Role::imm` a
signed immediate, plus `block`/`block2`/`upval`/`proto`/`nresults`. A role is
part of the format: an instruction whose operand names a pooled literal must say
`Role::k`, so the verifier bounds-checks it against the pool and checks its kind
instead of treating it as an immediate. The raw table ops `getindexraw`/
`setindexraw` are exactly that case (the historical `imm` spelling was wrong and
is fixed); `tests/ir_test.cpp` asserts the roles for every constant operand.

| opcode | operands | semantics |
| --- | --- | --- |
| `nop` | - | no effect |
| `loadk` | D K | `D = constants[K]` |
| `loadnil` | D | `D = nil` |
| `loadbool` | D I | `D = (I != 0)`; `I` must be 0 or 1 |
| `move` | D R | `D = R` (copy, no metamethod) |
| `vararg` | D N | `D..D+N-1 =` next `N` varargs; `N=-1` = all remaining, open |
| `add` | D R R | `D = a + b` |
| `sub` | D R R | `D = a - b` |
| `mul` | D R R | `D = a * b` |
| `div` | D R R | `D = a / b` (always float) |
| `idiv` | D R R | `D = a // b` |
| `mod` | D R R | `D = a % b` |
| `pow` | D R R | `D = a ^ b` |
| `concat` | D R R | `D = a .. b` (metamethod-capable) |
| `unm` | D R | `D = -a` |
| `len` | D R | `D = #a` (metamethod-capable) |
| `bnot` | D R | `D = ~a` |
| `band` | D R R | `D = a & b` |
| `bor` | D R R | `D = a \| b` |
| `bxor` | D R R | `D = a ~ b` |
| `shl` | D R R | `D = a << b` |
| `shr` | D R R | `D = a >> b` |
| `eq` | D R R | `D = (a == b)` (boolean, metamethod-capable) |
| `ne` | D R R | `D = (a ~= b)` |
| `lt` | D R R | `D = (a < b)` |
| `le` | D R R | `D = (a <= b)` |
| `gt` | D R R | `D = (a > b)` |
| `ge` | D R R | `D = (a >= b)` |
| `not` | D R | `D = not a` (Lua truthiness) |
| `newtable` | D I I | `D = {}`; hints are array/hash sizes (non-negative) |
| `gettable` | D R R | `D = t[k]`, honours `__index` |
| `getfield` | D R K | `D = t[string K]`, honours `__index` |
| `getindex` | D R K | `D = t[integer K]`, honours `__index` |
| `gettableraw` | D R R | raw `D = t[k]`, no metamethod |
| `getfieldraw` | D R K | raw string-key get |
| `getindexraw` | D R K | raw integer-key get |
| `settable` | R R R | `t[k] = v`, honours `__newindex` |
| `setfield` | R K R | `t[string K] = v`, honours `__newindex` |
| `setindex` | R K R | `t[integer K] = v`, honours `__newindex` |
| `settableraw` | R R R | raw store (table constructors use this) |
| `setfieldraw` | R K R | raw string-key store |
| `setindexraw` | R K R | raw integer-key store |
| `setlist` | R R c=I0 aux=N | `t[I0+i] =` N consecutive values from the second register, raw; `N=-1` consumes the immediately preceding open result list (`c=0` means `I0=1`). |
| `call` | D R c=N aux=nargs | call function in `R`, arguments `R+1 .. R+nargs`, results `D .. D+N-1`; `N=-1` keeps the list open, `N=0` discards |
| `tailcall` | - R aux=nargs | tail call function `R` with `nargs` arguments; returns its results |
| `closure` | D P | `D =` new closure of prototype `P` |
| `getupval` | D U | `D =` current value of upvalue `U` |
| `setupval` | U R | upvalue `U = R` |
| `close` | R | close upvalues and to-be-closed values at registers `>= R` |
| `tbc` | R | mark register `R` to-be-closed (metamethod checked at close) |
| `error` | R | raise `R` as a Lua error (terminator) |
| `yield` | R N | yield `N` values from `R`; `N=-1` yields all remaining |
| `safepoint` | U | GC safepoint; `U` indexes `gc_roots` |
| `jmp` | J | jump to block `J`; `aux=1` marks a source-level `goto` and `c` records the live-local count, `aux=0` is compiler control flow |
| `branch` | R J J | if `truthy(R)` jump to first target, else second (terminator) |
| `return` | R N | return `N` values from `R`; `N=-1` consumes an open list (terminator) |
| `method` | D R K aux=nargs | `D = R[K](R, R+1 .. R+nargs)`; exactly one result, `nargs` is never open |
| `mm` | D R R aux=event | `D =` explicit binary metamethod `event` applied to the two read values (fails when absent) |
| `mmun` | D R aux=event | `D =` explicit unary metamethod `event` applied to the read value |
| `getmetatable` | D R | `D =` raw metatable of `R` (no metamethod; `nil` when none) |
| `setmetatable` | R R | set the raw metatable of the first operand to the second (no metamethod) |
| `resume` | D R N aux=nargs | `D..D+N-1 =` resume thread `R` with `nargs` values from `R+1 ..`; `N=-1` is open |
| `forprep` | D R | prepare numeric-for state in `R..R+2`; set `D` to whether the loop enters |
| `forloop` | D R | advance prepared numeric-for state in `R..R+2`; set `D` to whether the loop repeats |

`method` is the only one of the six emitted by lowering (a single-result method
call, e.g. `local r = obj:m(1)`); the other five are reachable only from a
hand-written module and are documented as unreachable below. Their numeric
values are 56..61, the slots the generated executable vocabulary
(`generated_opcodes.hpp`) already reserves after `return`, so no earlier opcode
number moved. `mm`/`mmun` carry a `ccamr_mm_event` id in `aux`, bounded by
`kMetamethodEventCount` (= 29 today, cross-checked against `CCAMR_MM_COUNT` and
`MetaEvent` in the tests).

Numeric `for` lowers to `forprep` with the evaluated initial value, limit and
step at `R..R+2`. If the loop enters, those slots hold the internal index,
remaining unsigned iteration count (integer mode) or limit (float mode),
and step. `forloop` reads all three slots and updates the index and count
as needed. Both ops require a distinct result register `D`; a separate
`branch` selects the next block. The user variable is initialized from `R`
inside the body, independently of the internal index.

`concat` here is binary (the parser already produces the right-associated
`..` tree). Comparisons materialise a boolean; lowering does not use fused
comparison-and-branch opcodes, which keeps the vocabulary target-neutral.

## Block graph

Instructions live in `Block`s; each block ends with exactly one terminator
(`jmp`, `branch`, `return`, `tailcall`, `error`). `id` equals the block's vector
position. There is no implicit fallthrough: lowering always emits a terminator.
Blocks carry an optional label (the `::label::` they start at) and
`local_base`, the live-local count when the block started. A user `goto` may
leave scopes but not enter them: for `jmp aux=1`, the target's `local_base` must
be `<=` the `c` operand (live locals at the goto).

## Prototypes, closures and `_ENV`

* `Proto::parent` is the lexically enclosing prototype index, or `kNoParent`
  (`0xffffffff`) for the main chunk. Prototypes are indexed parent-before-child.
* Every prototype has upvalue 0 named `_ENV`. The main chunk receives it from the
  host as `parent_upvalue 0` (there is no parent register file); a nested
  prototype captures the parent's `_ENV` by `parent_upvalue`.
* Other upvalues capture a parent register (`parent_register`) or a parent
  upvalue (`parent_upvalue`). Capture chains are built by the resolver; the
  verifier checks the referenced parent register/upvalue is in range.
* An unqualified name that is not a local or upvalue is a global:
  `getupval rEnv, _ENV` followed by `getfield`/`setfield` with a string constant.
  This is the only `_ENV` treatment; `_ENV` itself may be shadowed like any
  local, in which case the resolver finds it normally.
* `Function` closures do not copy captured values: `parent_register` captures the
  *slot*, matching Lua's shared upvalue semantics.

## GC roots and safepoints

Each prototype has a `gc_roots` table of register ranges. Format-1 lowering
installs one conservative range `[0, num_registers)` and emits `safepoint 0` at
loop headers and immediately before every call-like instruction (`call`,
`tailcall`, `method`, and the hand-written `mm`/`mmun`/`resume`), in the same
block. The verifier requires every call-like instruction to be preceded by a
safepoint in its block and every referenced root range to be non-empty and in
bounds. A VM may replace this
conservative root with precise ranges; the format does not require it.

## Multi-result contexts

**Rule (enforced, `multret_context`):** an open result list exists only as an
*adjacent producer/consumer pair inside one block*.

* Producers: `call c=-1` and `vararg N=-1`.
* Consumers: `return N=-1`, `yield N=-1`, `setlist aux=-1`, `tailcall aux=-1`
  and `call aux=-1`.
* `safepoint` instructions are transparent between the pair (they neither read
  nor clobber the list).
* A producer must be followed by a consumer, and a consumer must be preceded by
  a producer, with only safepoints in between. An open list therefore can never
  be live at a block exit, at a jump/branch target, or across a merge: every
  register range the VM sees has a statically known length inside one block.

The corresponding adjustment is explicit: to cross a boundary, materialise the
list first. Local declaration and assignment name lists request an exact count
(`call c=N`), a table constructor's non-final fields use `setlist aux=N`, and a
call with a non-trailing argument list uses `call aux=nargs`. Lowering uses open
lists only for `return f()`, `return ...`, a trailing array field in a table
constructor, and a trailing call/vararg argument of a call (argument count
`kMulti`); `yield` is not emitted by format-1 lowering. An open argument list
may be consumed by a call that also produces an open result list.

## Lowering API and diagnostics

```cpp
Module lower(const Chunk&, const Limits& = {});             // throws Error
LowerResult lower_checked(const Chunk&, const Limits& = {}); // structured
```

`lower_checked` returns `LowerError{span, kind, name, message}` with kinds
`unresolved_name`, `const_assignment`, `break_outside_loop`, `unsupported`,
`limit`, `internal`. It resolves locals, upvalues, labels and globals, preserves
every expression/statement span on the generated instructions, enforces
`<const>` assignment rules, emits `tbc`/`close` for `<close>` locals, monitors
`Limits::instructions`, `Limits::locals` and `Limits::stack`, and reports
unresolved gotos/labels structurally (the parser normally rejects them first).
`lower` raises the first diagnostic as an `ErrorCategory::syntax` error.

## Canonical textual form

`format_module(module)` emits a deterministic, locale-free text form;
`parse_module(text)` parses it back with structured `TextError{line, message}`
diagnostics. The round-trip is byte-identical for canonical text.

```
module "<source>" main=<index>
const <i> nil
const <i> boolean 0|1
const <i> integer <decimal>
const <i> floating 0x<16 hex digits of IEEE-754 bits>
const <i> string "<escaped bytes>"
proto <p> name="<name>" parent=<index|none> params=<n> vararg=<0|1> regs=<n>
upvalue <u> "<name>" parent_register|parent_upvalue <index>
root <r> <first> <count>
block <id> label="<label>"
  <op> <a> <b> <c> <aux> @bo:bl:bc-be:el:ec
endproto
endmodule
```

Floating constants are encoded by exact bit pattern, so NaN payloads, signed
zero and infinities round-trip without relying on `strtod` or the locale.
Strings use `\" \\ \n \r \t \xNN` escapes (non-printable bytes are `\xNN`).
Spans are `@<begin offset>:<line>:<column>-<end offset>:<line>:<column>`.
Text parsing is bounded: 1 MiB of text, 200000 lines, 100000 instructions,
dense/in-order constants and prototypes, and a maximum of 256 upvalues per
prototype. Text is an interchange/debug form, **not** the untrusted-input
format: use `serialize.hpp` for that.

## Verifier (`ir_verify.hpp`)

```cpp
VerifyReport verify(const Module&, const Limits& = {});
void verify_or_throw(const Module&, const Limits& = {});
```

`VerifyReport::diagnostics` is a deterministic list of
`VerifyDiagnostic{severity, rule, proto, block, span, message}`;
`ok()` ignores warnings but requires zero errors. `verify` never throws for bad
input; `verify_or_throw` raises `ErrorCategory::internal` naming the first rule.

Rules (stable ids):

| rule | checked |
| --- | --- |
| `version` | `format_version == 1` |
| `structure` | main index, main has no parent/params, parents precede children, registers >= 1, params <= registers, at least one block, duplicate labels |
| `block_id` | `Block::id` equals vector position |
| `terminator` | every block non-empty, ends in exactly one terminator, no earlier terminator |
| `unreachable` | warning: block not reachable from block 0 (legal dead code, never an error) |
| `register_bounds` | every register operand/range inside `[0, num_registers)` |
| `constant_bounds` | every constant index inside the pool |
| `constant_typing` | field-name operand is a string constant; index operand (`getindex`, `setindex`, `getindexraw`, `setindexraw`) is an integer constant; `method` name is a string constant |
| `block_bounds` | jump/branch targets are real blocks |
| `proto_bounds` | `closure` prototype index is real |
| `upvalue_bounds` | `getupval`/`setupval` index, and capture parent register/upvalue index, in range |
| `upvalue_legality` | main prototype's host `_ENV` shape; capture descriptors are one of the two kinds |
| `arity` | call frame (`R+1+nargs`), result ranges, return/yield/setlist counts, `method`/`resume` argument and result ranges, `mm`/`mmun` event ids, `loadbool`/`newtable` immediates |
| `vararg_legality` | `vararg` only in a variadic prototype |
| `goto_scope` | user `goto` (`jmp aux=1`) does not enter a local scope; live-local count valid |
| `multret_context` | open producer/consumer pairing inside one block (see "Multi-result contexts") |
| `safepoint_root` | safepoint root index and every GC root range are valid; every call-like instruction (`call`, `tailcall`, `method`, `mm`, `mmun`, `resume`) is preceded by a safepoint in its block |
| `definite_assignment` | conservative dataflow: every register read is definitely assigned on all paths |
| `size_limit` | constants/blocks/instructions/registers/upvalues against `Limits` |

`definite_assignment` is a greatest-fixpoint must-analysis over the block graph.
Unreachable blocks are skipped for that rule (they still need valid bounds and
terminators). Warnings never make `ok()` false.

## Optimisation (`optimize`)

```cpp
struct OptimizeStats { std::size_t folded, removed; bool changed() const; };
OptimizeStats optimize(Module&, const Limits& = {});
```

`optimize` is **verifier-gated** and deterministic. It throws
`ErrorCategory::internal` unless the input module passes `verify`, works on a
copy, and re-verifies the copy with the same `Limits` before committing it: a
module that leaves `optimize` always satisfies every format-1 invariant, and a
failing run leaves the caller's module untouched.

Two bounded, local transformations run per block:

1. **Constant folding** of pure number/bit-vector ops whose operands are the
   results of `loadk` earlier in the same block. Only operations that can never
   raise are folded: `add`, `sub`, `mul`, `div`, `pow`, `unm`, `band`, `bor`,
   `bxor`, `bnot`, `shl`, `shr`. Integer results wrap (two's complement, Lua
   5.4 semantics), shifts follow `luaV_shiftl` (negative counts shift the other
   way, `|count| >= 64` yields 0, the shift is on the unsigned bit pattern),
   and floating results keep exact IEEE bits (including `-0.0`, infinities and
   NaN payloads; the constant pool de-duplicates bit-exactly, not with `==`).
   `idiv`/`mod` are *not* folded (zero divisor and fractional-float errors), and
   comparisons are not folded (coercions and NaN ordering). A folded instruction
   becomes a `loadk` with the same destination and span.
2. **Dead-store elimination** of pure instructions whose written registers are
   dead on every path, using a whole-procedure liveness fixpoint over the block
   graph. Only `nop`, `loadk`, `loadnil`, `loadbool`, `move`, `closure`,
   `getupval`, `newtable`, `getmetatable` and a closed-count `vararg` are
   deletable. Everything that can call a metamethod or native (`add`..`shr`,
   `concat`, `len`, `get*`, `set*`, `setlist`, `call`, `tailcall`, `method`,
   `mm`, `mmun`, `resume`), that has a synchronisation or unwinding effect
   (`safepoint`, `close`, `tbc`, `setupval`, `error`), that stores, or that
   controls flow is kept, so folding never moves work across an effect and
   errors are never dropped or reordered. Terminators are never removed.

Folding assumes the standard number metatable: `debug.setmetatable` on numbers
is not supported by this implementation, so a number never dispatches a
metamethod. Removing an unused `newtable`/`closure` is observable only through
allocation failure, which the bounded allocator reports through `Limits`.
`tests/ir_test.cpp` covers folding shapes, wrap/shift/`-0.0` edge cases, "no
folding across effects or errors", the deletable-op inventory, determinism, the
fixpoint, and rejection of an invalid input module; `tests/bytecode_test.cpp`
checks optimised/unoptimised execution parity through the reference VM.

## Binary serialization (`serialize.hpp`)

`serialize(const Module&, const Limits& = {})` first runs the verifier and
throws `ErrorCategory::internal` for an invalid module, then emits a
little-endian container:

```
"CCIR" | u16 version=1 | u16 flags=0 | u32 body_size | u32 crc32(body)
       | body | "CCIX"
```

`deserialize(bytes[, Limits])` accepts `std::vector<std::uint8_t>`,
`std::string_view` or `(pointer, size)` and returns
`DeserializeResult{module, errors}`; it never throws for hostile bytes. It
rejects: input over 64 MiB, short magic/header, unknown version or flags,
truncated/missing trailer, CRC-32 mismatch, bad trailer, trailing bytes,
unknown constant kind/opcode/upvalue source, out-of-range lengths/counts, and
unconsumed body bytes. Counts are checked against `Limits` **before** reserving
storage, nested strings against `Limits::string_bytes`, and the decoded module
is run through `verify` before it is exposed. The format is deterministic: the
same verified module produces the same bytes on every host (no padding, no host
endianness, no locale).

### Compatibility policy

Format 1 is the only supported version. Any incompatible change (new/changed
field, opcode renumbering, different invariants) bumps `kFormatVersion` **and**
`kSerializeVersion`; readers reject an unknown version instead of guessing.
Additive helper functions may appear without a version bump, but no new bytes
may appear inside an existing version. Opcode numeric values, `OpInfo` order,
constant kind values and upvalue source values are part of format 1.

The six metatable/coroutine opcodes (`method`, `mm`, `mmun`, `getmetatable`,
`setmetatable`, `resume`) were appended at 56..61: they occupy slots the
generated vocabulary already reserved after `return`, no existing number moved,
no `Instr` field or container byte changed, and the constant pool encoding is
unchanged, so format 1 and serialization version 1 are unchanged. An older
format-1 reader that does not know those names rejects them as unknown opcodes,
which is the honest failure mode for a module that uses them.

## Known gaps (honest status)

* The optimiser is deliberately small: block-local constant folding for pure
  number/bit-vector ops plus dead-store elimination. No global value numbering,
  no common-subexpression elimination, no inlining, no loop-invariant hoisting,
  no register coalescing and no comparison/branch folding.
* `method` is a single-result opcode: an open multi-result method call
  (`local a, b = obj:m()`) keeps the explicit `getfield` + `call` lowering,
  because a 4-operand instruction cannot carry both the name constant and an
  encoded result count. `mm`/`mmun`/`getmetatable`/`setmetatable`/`resume`,
  `tailcall` and `yield` are not emitted by format-1 lowering; they are
  verifier-checked only for hand-written modules, because the corresponding
  runtime facilities are reached through library calls, not syntax, and forcing
  `mm` from lowering would change error text and semantics.
* `<close>` closability is checked at run time by the VM (`__close`), not by the
  verifier, which cannot know the value type.
* The reference VM (`vm.hpp`) and bytecode lowering (`bytecode.hpp`) are owned by
  other tasks; this header does not execute IR and does not claim bytecode
  parity. `backend_status` remains the authority on target support.
