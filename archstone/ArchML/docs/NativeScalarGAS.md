# AMD64 and AArch64 native scalar GAS

The opt-in native profile generates a C99 library and an `archml-backend`
driver. They accept [runtime MachineIR v1](MachineIR.md) (in-memory or text),
verify typed SSA, symbols, operand kinds, dominance, and call/edge signatures,
and lower directly to GAS in-process. The library does not invoke an assembler,
compiler, linker, or emulator. The legacy X-macro pipeline is separate.

| Input spec (exact canonical ArchDB) | Profile | Output |
| --- | --- | --- |
| [`stdspec/amd64/root.arch`](../stdspec/amd64/root.arch) | `AMD64/SysVAMD64` LP64 with SSE2 scalar FP and x87 | ELF GAS (AT&T), default or PIC |
| [`stdspec/aarch64/root.arch`](../stdspec/aarch64/root.arch) | `AArch64/AAPCS64` LP64 with baseline scalar FP and binary128 transport | ELF GAS (little-endian A64), default or PIC |

Generation checks the declared ABI v2 fields against the supported scalar
calling convention and pins a SHA-256 of the full, canonical ArchDB. A renamed
or altered database, missing ABI, or a different requested ABI is not accepted.
The selected stdspecs model only a few ISA instructions. The lowering rules
use reviewed baseline ISA sequences in addition to those instructions; there
are no claims that these rules were derived from ArchSem, or that the broader
instruction set can be encoded or emulated from the spec.

For example, from `archstone/ArchML`:

```sh
python3 -m archml compile stdspec/amd64/root.arch -o amd64.archdb
python3 -m archml irgen gated --archdb amd64.archdb \
  --profile native --abi SysVAMD64 --no-oracle -o generated
cmake -S generated -B build
cmake --build build
build/archml-backend --input input.mir > output.s
```

Use `stdspec/aarch64/root.arch` and `--abi AAPCS64` for AArch64. The generated
`Backend.h` uses the same public C ABI and MachineIR schema as RV64. A static
library build for either new provider compiles the shared `Backend.c`,
`Legalizer.c`, `MIRText.c`, `NativeVerify.c`, and `ScalarGAS.c`, plus the selected
`AMD64GAS.c` or `AArch64GAS.c` and generated `NativeABIData.c`.
`NativeDriver.c` is only needed for the CLI.

## Covered MachineIR

- Arbitrary 64-bit constants and copies; wraparound add, subtract, multiply,
  bitwise operators, shifts masked to six bits, and normalized equality and
  signed/unsigned comparisons. Division and remainder are total, including zero
  divisors and signed minimum divided by −1. Checked signed add, subtract,
  multiply, and divide signal a breakpoint on failure.
- Integer truncation, zero extension, and sign extension for retained widths
  of 1–64; explicit, bit-preserving data/function pointer conversions. There
  are no implicit casts or pointer-kind interchange.
- Conditional and unconditional transfers, simultaneous block-parameter
  copies (including cycles), loops, scalar and void returns, and trap
  terminators.
- Naturally aligned 8/16/32-bit integer loads/stores and 64-bit integer, data
  pointer, and code pointer loads/stores with signed 12-bit displacements.
  Narrow loads extend explicitly. Clients supply valid, aligned effective
  addresses. Static locals and initialized, zero-filled, and external global
  words are supported, as are `ptr_add`, `global_addr`, and `func_addr`.
- Direct and indirect calls with validated declared signatures. A dynamically
  obtained function pointer must obey its declared MachineIR signature. There
  are at most 128 arguments and at most one result.
- IEEE binary32 and binary64 constants, arithmetic, negation, ordered
  comparisons, object loads/stores, format conversions, signed/unsigned
  integer conversions, and fixed-arity mixed FP/integer/pointer signatures.
  See [MachineIR](MachineIR.md#floating-point-operations) for exact types.

## Stack and symbols

Each SSA value has an 8-byte stack home, or 16 bytes for AMD64 `f80` and
AArch64 `f128`.
Edge copies first stage every source
in a dedicated frame area. The frame also reserves the largest outgoing
stack-argument area starting at pre-call SP. Homes, staging, locals, and
saved frame/return slots do not overlap. Fixed frames are limited to 64 KiB;
locals may require up to 16-byte alignment. Dynamic frames preserve a fixed
base (`rbp` or `x19`) for homes and locals while using current SP for outgoing
arguments. `stack_alloc` rounds up and probes in 4096-byte steps; `stack_free`
releases the most recent allocation, subject to the producer's LIFO contract.

| ABI property | AMD64 | AArch64 |
| --- | --- | --- |
| Integer/pointer argument registers | `rdi`, `rsi`, `rdx`, `rcx`, `r8`, `r9` | `x0`–`x7` |
| FP argument registers (separate bank) | `xmm0`–`xmm7` | `v0`–`v7` (`s`/`d`/`q`) |
| First overflow argument, relative to incoming SP | `rsp + 8` | `sp` |
| Call boundary | `rsp` aligned to 16 before `call`; callee entry has residue 8 | `sp` aligned to 16 before and after `bl`/`blr` |
| Integer/pointer result | `rax` | `x0` |
| FP result | `xmm0` for `f32`/`f64`; `ST(0)` for `f80` | `s0`, `d0`, or `q0` |
| Return address | `call` pushes it; `ret` pops it | `x30`; non-leaf functions save it and preserve `x29` with an AAPCS frame record |

Each class fills its own bank before using stack slots. Overflow from both
classes shares one stack area in argument order with eight-byte slots, including
for `f32`. AMD64 `f80` arguments always take 16-byte-aligned, 16-byte stack
slots and consume no GP or SSE register. An AArch64 `f128` argument fills an FP
register if available, otherwise it takes a 16-byte-aligned, 16-byte stack slot.
The FP rules are reviewed profile behavior; the pinned ABI v2 data describes
the integer bank.

Default address materialization assumes statically resolved, nearby code/data:
RIP-relative `lea` on AMD64 and `adrp`/`add` on AArch64. The assembly-only
`ARCHML_BACKEND_PIC` flag (`--pic`) materializes data and function addresses
through the ELF GOT: RIP-relative GOTPCREL loads on AMD64 and `adrp`/`ldr`
with GOT page/low relocations on AArch64. Direct calls use the ELF PLT where
required. Both targets leave object production, relocation, and range checks
to external tools.

These providers use fixed stack homes and input instruction order. There is no
native raw encoder, physical record stream, scheduler, alternate ABI, general
wide FP arithmetic on AArch64, complex FP, SIMD IR, aggregates, atomics, unwind,
or TLS. Unsupported
formats, invalid inputs, cancelled work, and limit violations return a
diagnostic and do not publish any artifact. The existing `assemble_object`
and `link_executable` Python bridges remain RV64-only.

## Variadic calls and callees

SysV AMD64 sets `%al` to the number of SSE argument registers used before every
call, including indirect calls. A producer can supply a fixed scalar signature
for an ABI-compatible call to an external variadic function, and must perform
the source language's default argument promotions and check compatibility.

`amd64_va_start LIST` and `aarch64_va_start LIST` initialize a `va_list` object
addressed by `LIST`; supply 24 bytes aligned to 8 bytes for SysV AMD64, and
32 bytes aligned to 8 bytes for AAPCS64. A function containing the operation
must have at least one named parameter. Its prologue saves the incoming
anonymous GP and FP argument registers and the operation records those save
areas and the incoming stack cursor. MIR does not expose a generic `va_arg`,
`va_copy`, or `va_end`, nor a variadic function type.

## AMD64 x87 operations

`amd64_x87_pack`, `amd64_x87_low`, and `amd64_x87_high` transport an `f80`
payload as a 64-bit significand and a 16-bit sign/exponent. The arithmetic
and conversion instructions instead address extended-precision objects
with `ptr` values; the producer provides valid storage for the 10-byte
payload. SysV `long double` objects use 16-byte size and alignment.

| Text instruction | Contract |
| --- | --- |
| `amd64_x87_add/sub/mul/div LHS RHS` | Read both objects and store the result to `LHS`. |
| `amd64_x87_eq/lt/le DST LHS RHS` | Ordered comparison, returning `i64` zero or one; unordered returns zero. |
| `amd64_x87_from_fp PTR SRC` | Store the converted `f32` or `f64` source in the object. |
| `amd64_x87_from_si/ui PTR SRC` | Store an extended value converted from signed or unsigned `i64`. |
| `amd64_x87_to_fp DST PTR` | Convert the object directly to `f32` or `f64`. |
| `amd64_x87_to_si/ui DST PTR` | Truncate toward zero to signed or unsigned `i64`; out-of-range results are unspecified. |

## Independent verification

Run from `archstone/ArchML`:

```sh
python3 -m unittest discover -s tests -p 'test_native_scalar_gas.py' -v
```

Tests build the generated host libraries with strict C99 flags and check
fingerprint/ABI failures, rejected output options, the in-memory C ABI,
cancellation, and atomic output limits. They compare emitted scalar arithmetic
and conversions to Python reference values, compare FP operations and mixed
register/stack calls against independently compiled C, and execute the linked
ABI, CFG, and memory cases. AMD64 uses the native GNU assembler/linker and CPU. Its PIC
test links and loads a shared object and checks both data/function
interposition and the scalar variadic call protocol. AArch64 uses GNU cross
binutils if found or Clang's AArch64 integrated assembler and LLD, and runs in
native AArch64 Linux or QEMU user mode. The AArch64 PIC test checks dynamic GOT
and PLT relocations in a cross-linked shared object and executes the PIC code
in a statically linked binary. Set `ARCHML_QEMU_AARCH64` to a QEMU
executable outside `PATH`. These are regression checks, not general proofs of
translation correctness.
