# Cephyr ABI lowering: implemented rules, evidence and gaps

This document records the calling-convention rules that Cephyr's native
backends actually implement, the evidence for each claim, and the cases that
are rejected or silently unsupported. It describes the code as of the
`cornerstone/Cephyr` revision this file was added to; it is not a statement of
intent.

The conformance suite is
`tests/test_cephyr_abi_aggregates.py`:

```
python3 tests/test_cephyr_abi_aggregates.py \
    --cephyr /mnt/nvme/libstone/build/cephyr-profiles-make/cephyr
```

Last recorded run: **29 tests, 27 passed, 2 skipped, 1 expected failure,
exit 0**. The single expected failure is DEFECT-1 below (a real defect, not a
pass).

## 1. Where the rules live

| Concern | Implementation |
| --- | --- |
| Integer argument/result registers, stack alignment, caller/callee-saved sets | `cornerstone/Archon/stdspec/{amd64,aarch64}/root.arch` (`abi_facts_v2`) |
| Which targets enable scalar FP and aggregate lowering | `src/main.cpp` (`native_scalar_fp`, `native_rv64_lp64`, `native_rv64_record_abi`) |
| Aggregate classification and rejection diagnostics | `src/lower.cpp` (`record_abi`, `record_abi_error`, `abi_parameter_types`) |
| Variadic `va_list` machinery | `src/lower_expr.cpp`, `src/lower_stmt.cpp`, `src/lower.cpp` |

`src/main.cpp` sets:

```cpp
const bool native_rv64_lp64 = native_layout &&
    provider->architecture == "RISCV64IM" && provider->abi == "LP64";
const bool native_scalar_fp = native_layout &&
    (provider->architecture == "AMD64" || provider->architecture == "AArch64");
prep->native_rv64_record_abi = native_rv64_lp64;
```

Consequently **`RISCV64IM`/`LP64` is the only backend that lowers by-value
aggregates**. AMD64 and AArch64 reject every by-value aggregate with
`cephyr.abi.aggregate`.

## 2. AMD64 — SysV AMD64 (LP64)

### 2.1 Integer arguments

`abi_facts_v2 SysVAMD64` declares:

```
args = [rdi, rsi, rdx, rcx, r8, r9];
result = rax;
stack_align = 16;
stack_entry_remainder = 8;   // near CALL pushed an 8-byte return PC
stack_slot_bytes = 8;
stack_arg_offset = 8;
stack_growth = downward;
```

Integer/pointer arguments fill `rdi, rsi, rdx, rcx, r8, r9` in order and then
continue in 8-byte stack slots at `8(%rsp)`, `16(%rsp)`, … The result is
returned in `rax`.

**Evidence** — `tests/test_cephyr_abi_aggregates.py::Amd64RunnableAbi::
test_int_register_and_stack` compiles a ten-argument callee with Cephyr, calls
it from a GCC-compiled translation unit, and compares against a reference
computed by GCC. It passes, so the register→stack transition at the
six-argument boundary agrees with the host ABI.

### 2.2 Floating-point arguments

AMD64 scalar FP is enabled by `native_scalar_fp`. `double` arguments use the
SSE register file (`xmm0`…`xmm7`) independently of the integer sequence, then
spill to stack slots.

**Evidence** — emitted assembly for

```c
double abi_mixed(long a, double b, long c, double d, long e,
                 double f, long g, double h, long i, double j);
```

shows the prologue spilling `rdi, xmm0, rsi, xmm1, rdx, xmm2, rcx, xmm3,
r8, xmm4` — integer and FP registers advance independently.
`test_double_register_and_stack` and `test_mixed_integer_and_double` exercise
this across the register/stack boundary and pass against a GCC caller.

### 2.3 Variadic calls

`__CEPHYR_HAS_AMD64_STDARG` is defined for AMD64; `va_list` is the SysV
24-byte structure (`tests/test_cephyr_c11_amd64_stdarg.py` static-asserts
`sizeof(va_list) == 24`, `_Alignof(va_list) == 8`). Both directions are
implemented:

* Cephyr callee receiving `double` varargs —
  `test_variadic_receive_double` (Cephyr reads five doubles passed by a GCC
  caller).
* Cephyr caller sending `double` varargs —
  `test_variadic_send_double` (Cephyr calls a GCC-defined `host_vsum`).

Both pass. `float` varargs are promoted to `double`; `va_arg(ap, float)` is
rejected (`tests/test_cephyr_c11_amd64_stdarg.py`).

### 2.4 Aggregates

Every by-value aggregate is rejected:

```
$ cephyr --target=x86_64-linux-gnu -fsyntax-only s.c
s.c:1: error[cephyr.abi.aggregate]: by-value aggregate ABI is only supported
    on the bundled RV64IM LP64 backend
```

This applies to parameters and results alike. Aggregates reached through a
pointer are fully supported and are the documented workaround:

* `test_aggregate_by_pointer_callee` / `test_aggregate_by_pointer_caller`
  (Cephyr callee and Cephyr caller, both cross-checked against GCC).
* `test_mixed_float_int_aggregate_by_pointer` — `struct { int tag; double
  value; }` through a pointer.
* `test_bit_field_aggregate_in_memory` — bit-field struct read through a
  pointer.
* `test_large_aggregate_return_via_out_parameter` — a 48-byte struct returned
  through an explicit out-parameter (the substitute for `sret`).

All pass.

## 3. AArch64 — AAPCS64 (LP64)

`abi_facts_v2 AAPCS64` declares:

```
args = [x0, x1, x2, x3, x4, x5, x6, x7];
result = x0;
return_address = register(x30);
stack_align = 16;
stack_entry_remainder = 0;
stack_slot_bytes = 8;
stack_arg_offset = 0;
unallocatable = [x18, xzr];
```

Scalar FP is enabled (`__CEPHYR_HAS_AARCH64_STDARG`,
`__CEPHYR_HAS_BINARY128_ABI`), and the AAPCS64 variadic path is exercised by
`tests/test_cephyr_c11_aarch64_stdarg.py`.

By-value aggregates are **not implemented** and are rejected with the same
`cephyr.abi.aggregate` diagnostic as AMD64
(`Amd64AggregateRejection::test_aarch64_by_value_rejected`, which runs without
any cross toolchain because the rejection happens in the frontend).

Execution rows for AArch64 require `aarch64-linux-gnu-gcc` and `qemu-aarch64`;
neither is present in this environment, so
`AArch64AggregateRows::test_aarch64_aggregate_execution` skips with a printed
reason.

## 4. RV64IM — LP64 (soft float)

This is the only backend with by-value aggregate lowering.

### 4.1 Classification

`record_abi` in `src/lower.cpp`:

```cpp
return size <= 8  ? RecordABI::word
     : size <= 16 ? RecordABI::pair
     :              RecordABI::indirect;
```

| Size (bytes) | Class | Parameter | Result |
| --- | --- | --- | --- |
| `<= 8` | `word` | one integer slot (`i64`) | one integer slot in `a0` |
| `9 … 16` | `pair` | two integer slots (`i64`, `i64`) | two words via a private buffer thunk |
| `> 16` | `indirect` | pointer to a caller-owned copy | hidden `sret` pointer in `a0` |

Alignment above 8 bytes is rejected, so the size→class mapping is unambiguous
for the accepted subset.

### 4.2 Evidence

`Rv64AggregateClassification` reads the emitted MIR (`--emit-mir`), which
requires no cross toolchain, and asserts:

| Test | Struct | Assertion |
| --- | --- | --- |
| `test_word_parameter_is_one_integer_slot` | `{ long a; }` | `function fw i64 1 …` / `types i64` |
| `test_pair_parameter_is_two_integer_slots` | `{ long a, b; }` | `function fp i64 2 …` / `types i64 i64` |
| `test_indirect_parameter_is_a_pointer` | `{ long a, b, c; }` | `function fi i64 1 …` / `types ptr` |
| `test_word_return_is_one_integer_slot` | `{ long a; }` return | result `i64`, no parameters |
| `test_pair_return_uses_private_buffer_body` | `{ long a, b; }` return | `__cephyr_tu_record_pair_body_0` has result `void` and one `ptr` parameter |
| `test_indirect_return_uses_a_hidden_pointer` | `{ long a, b, c; }` return | result `void`, one `ptr` parameter |

The same classification is visible in the assembly: the `fw` callee spills
only `x10`, `fp` spills `x10` and `x11`, and `fi` spills `x10` and then loads
through it.

### 4.3 Restrictions (all rejected, never miscompiled)

| Condition | Diagnostic |
| --- | --- |
| record with an anonymous member | `does not support records containing anonymous members` |
| record with a bit-field | `does not support records containing bit-fields` |
| variadic function with an aggregate | `requires a fixed prototype` |
| incomplete record | `requires a complete structure or union` |
| `_Alignas(>8)` | `does not support records aligned above 8 bytes` |
| non-integer/pointer member (e.g. `double`), `volatile`, or flexible array | `requires integer or pointer members, without volatile members or flexible arrays` |
| more slots than `ARCHON_MIR_MAX_PARAMS` | `exceeds the native argument slot limit` |

`Amd64AggregateRejection::test_rv64_overaligned_aggregate_rejected` and
`test_rv64_float_member_aggregate_rejected` execute these checks directly
(they need only Cephyr).

### 4.4 Execution

RV64 aggregate *execution* needs a riscv64 emulator. None is installed here,
so `Rv64AggregateClassification::test_aggregate_execution` skips with:

```
no riscv64 emulator (qemu-riscv64) available; RV64 aggregate execution not run
```

`test_aggregate_objects_assemble` still compiles the aggregate translation
unit to a real RV64 object, so the lowering path is exercised even without an
emulator.

## 5. Test matrix

| Row | Target | Needs | Status here |
| --- | --- | --- | --- |
| scalar int args, register→stack | AMD64 | host x86_64 + `cc` | runs, passes |
| scalar double args, register→stack | AMD64 | host x86_64 + `cc` | runs, passes |
| mixed int/double args | AMD64 | host x86_64 + `cc` | runs, passes |
| variadic receive `double` | AMD64 | host x86_64 + `cc` | runs, passes |
| variadic send `double` | AMD64 | host x86_64 + `cc` | runs, passes |
| aggregate by pointer (callee + caller) | AMD64 | host x86_64 + `cc` | runs, passes |
| mixed float/int aggregate by pointer | AMD64 | host x86_64 + `cc` | runs, passes |
| bit-field aggregate in memory | AMD64 | host x86_64 + `cc` | runs, passes |
| large aggregate return via out-parameter | AMD64 | host x86_64 + `cc` | runs, passes |
| by-value aggregate rejection | AMD64, AArch64 | Cephyr only | runs, passes |
| RV64 word/pair/indirect classification | RV64 | Cephyr only | runs, passes |
| RV64 aggregate execution | RV64 | cross linker + `qemu-riscv64` | **skipped** (no emulator) |
| AArch64 aggregate execution | AArch64 | `aarch64-linux-gnu-gcc` + `qemu-aarch64` | **skipped** (no toolchain, no emulator) |

## 6. Known gaps and defects

### GAP-1 — by-value aggregates unimplemented on AMD64 and AArch64

`src/lower.cpp` gates the entire aggregate path on `native_rv64_record_abi`.
AMD64 and AArch64 therefore cannot pass or return a struct by value at all,
even for the trivial `{ int a; }` case that both ABIs classify into a single
integer register. This is a deliberate, diagnosed limitation, not a silent
miscompile, but it means Cephyr cannot compile the majority of real-world C
headers for the two most common targets without source changes. The
workaround is pointer passing, which is fully tested.

### GAP-2 — floating-point aggregates unsupported everywhere

Even on RV64, a record containing a `double` (or `float`) is rejected. SysV
AMD64 would classify `{ float, float }` into one SSE register and AAPCS64
would use `v0`; neither is implemented. `struct { int; double; }` is rejected
on all three targets.

### GAP-3 — bit-fields in by-value aggregates unsupported

Bit-field records are rejected even on RV64 (`contains_bit_field`). They work
when accessed through a pointer.

### GAP-4 — over-aligned aggregates (`_Alignas(>8)`) unsupported

RV64 rejects them; AMD64/AArch64 reject all aggregates anyway.

### GAP-5 — variadic functions cannot take or return aggregates

`record_abi_error` requires a fixed prototype whenever any aggregate appears
in the signature.

### GAP-6 — `long double` aggregate members

`by-value long double requires the SysV AMD64 x87 ABI` is emitted when
`extended_real()` is used outside the AMD64 x87 or RV64 binary128 paths. This
is a scalar rule, but it also blocks any aggregate that would contain a
`long double`.

### DEFECT-1 — `#pragma pack` is silently ignored (real defect)

**Reproducer**

```c
#pragma pack(push, 1)
struct Packed { char c; int i; };
#pragma pack(pop)
long abi_size(void)   { return (long)sizeof(struct Packed); }
long abi_offset(void) { return (long)__builtin_offsetof(struct Packed, i); }
```

**Observed** (Cephyr, AMD64): `sizeof == 8`, `offsetof(i) == 4`, and
`-fsyntax-only` exits 0 with **no diagnostic at all**.

**Expected** (C11 plus the `#pragma pack` contract, confirmed with GCC):
`sizeof == 5`, `offsetof(i) == 1`.

**Impact**: any translation unit compiled by Cephyr that uses `#pragma pack`
is laid out differently from every other toolchain, with no warning. A struct
shared across the ABI boundary is silently misread. `__attribute__((packed))`
is rejected (`error[cephyr.parse]: GCC declaration extensions are
unsupported`), so there is no way to request a packed layout at all.

**Tests**: `KnownDefects::test_pragma_pack_is_silently_ignored` pins the
silent acceptance; `KnownDefects::
test_packed_struct_layout_matches_natural_expectation` is the reproducer and
is marked `@unittest.expectedFailure` so the suite stays green while the
defect is open. When the defect is fixed that test reports an *unexpected
success*, which is the signal to remove the marker.

**Suggested fix** (outside this worker's ownership): honour `#pragma pack`
in the record layout pass, or reject it with a `cephyr.abi.layout`
diagnostic. Silently ignoring it is the only unacceptable option.

## 7. Not covered by this suite

* `sret` for AMD64/AArch64 — not implemented, so there is nothing to test.
* Register-pair returns for AMD64 (`rax:rdx`) — not implemented.
* AAPCS64 homogeneous floating-point aggregates (HFA) — not implemented.
* Structure passing across the dynamic-linker boundary on cross targets —
  needs the absent cross toolchains.
* `long double` aggregate members — blocked by GAP-6.

These are listed so that a future reader does not mistake the passing suite
for complete ABI coverage.
