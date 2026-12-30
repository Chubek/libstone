# RV64 LP64 calling convention

The native RV64I and RV64IM profiles share the little-endian LP64 integer calling
convention. Both support `I64`, `PTR`, and `FUNC_PTR` as one 64-bit word. RV64IM
also transports `F32`, `F64`, and `F128` using the integer calling convention;
RV64I rejects these types. Global words are laid out consecutively
in declaration order within each array, least-significant byte first. Defined
arrays with initializers are placed in `.data`; zero-initialized arrays are in
`.bss`. An array declaration with zero words refers to external data. A `VOID`
result has no storage. Explicit frame locals are byte ranges with the size
and alignment given in their declarations.

## Calls and returns

Functions and imports declare at most 128 parameters. The ABI processes
arguments in order using a zero-based word-slot cursor:

| Word slot | Location at callee entry |
| --- | --- |
| `0`–`7` | `a0`–`a7` (`x10`–`x17`) |
| `8` and up | `sp + 8 * (slot - 8)` |

`I64`, both pointer types, `F32`, and `F64` consume one word slot. Only the
low 32 bits of an `F32` word hold the FP payload. `F128` consumes two words
in low/high order: it can occupy two consecutive argument registers, split
across `a7` and stack slot zero, or occupy two stack slots starting at a
16-byte-aligned address. Only the entirely stacked case introduces padding.

The stack grows downward and `sp` is 16-byte aligned. The caller reserves
outgoing space at pre-call `sp`, sized for the largest call in the function.
It places stack arguments there before filling the argument registers.
There is no shadow area for register arguments. After allocating its fixed
frame, the callee reads stack parameters at offset `frame_size + 8 * (slot -
8)` from the fixed base. The callee copies all incoming parameters to
its own stack homes before executing the first block.

A one-word result is in `a0` (`x10`); `F128` returns low/high words in
`a0`/`a1`. A void call does not read a result.
GAS emits a direct call as `call symbol`, a relocatable PC-relative
`auipc`/`jalr` pair. `ARCHML_MIR_FUNC_ADDR` produces a `FUNC_PTR` to a named
function or import. The static linker resolves both PC-relative references;
in [raw output](BinaryEmission.md#raw-instruction-bytes) both refer to the
current function and are resolved during emission. Unlike a data `PTR`, a
`FUNC_PTR` is not an address for memory operations or pointer arithmetic.

`ARCHML_MIR_CALL_INDIRECT` uses its symbol only to identify a declared function
or import signature. The verifier rejects known signature mismatches; for
runtime targets, the caller must supply a `FUNC_PTR` whose target matches the
signature. After marshaling arguments, the backend reads the target into `t2`
and emits `jalr ra, 0(t2)`. Both call forms preserve the caller's own return
address in its frame. Aggregate argument and result classification is absent.

`t0`–`t2` (`x5`–`x7`) are reserved scratch registers, and `t3` (`x28`) is
reserved for frame-address and branch expansion. `t4`–`t6` (`x29`–`x31`) can
hold block-local values, but no value live across a call is kept in them. No
callee-saved general-purpose registers are allocated as value homes; a dynamic
frame reserves and preserves `s0` as its fixed base.

## Variadic callees

On RV64IM, `rv64_va_start LIST` stores the cursor for the first unnamed
argument to the 8-byte `va_list` object addressed by `LIST`. If named
arguments leave integer argument registers unused, the prologue saves the
remaining registers in a contiguous area immediately below the incoming
stack arguments. Otherwise the cursor starts after the named stack slots.
The producer handles consuming and copying the list. Ordinary MIR calls
use fixed-prototype classification and do not implement the psABI's special
alignment/stack rules for anonymous variadic arguments.
