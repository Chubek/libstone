# SYCL device-code profile: Physical64/OpenCL SPIR-V

`root.arch` defines **SYCLSPIRV64OpenCL**, a selected encoding/decoding profile
for SPIR-V instructions occurring in a SYCL device kernel compiled for a
64-bit OpenCL-style SPIR-V environment. SYCL is a C++ programming model, not an
instruction set; it may target other execution environments and backends. This
profile does not claim to model SYCL itself or every SYCL device image.

The separate [`../spir-v/root.arch`](../spir-v/root.arch) is a generic selected
SPIR-V codec. This profile concentrates instead on the module declarations,
kernel parameter, address conversions and aligned store in `store.cpp`. The
architecture imports its own `kernel.arch`: ArchML imports are resolved as
child paths of the importing file and cannot directly import the sibling's
architecture root. There is deliberately no emulator or scalar register ABI.

## What is encoded

Selected capability declarations (Kernel, Addresses, GenericPointer, Int64,
Int8), `OpMemoryModel Physical64 OpenCL`, `OpExecutionMode ... ContractionOff`,
integer and pointer types, one-parameter function types, single-word literal
constants, function/parameter/label/return/end, pointer/integer conversions,
and aligned stores. Formats have one to five 32-bit words. Result IDs and
references are unsigned raw words, *not* hardware registers. Assembly syntax
places result type before result ID, e.g. `OpFunctionParameter %3 %11`.
To avoid duplicate ArchML mnemonic names, capability and pointer-storage-class
spellings use `OpCapability.Kernel` and `OpTypePointer.CrossWorkgroup`; they
are not SPIRV-Tools textual syntax. Other enumerants fixed by the profile are
shown by name.

ArchML emits raw little-endian instruction records only, without the SPIR-V
header, entry point, strings, or whole-module validation. It does not check ID
uniqueness, valid type relationships, capabilities, logical layout, alignment
validity, or memory semantics; zero IDs and other invalid combinations may
encode. No instruction has executable semantics. `OpConstant` handles only
one literal word; the caller must choose a compatible result type. Other forms
of these variable-operand instructions are not covered. The unsigned
`OpTypeInt` signedness field is fixed to zero as in this Kernel example.
The output is not by itself a complete module.

`encoding-golden.tsv` records 23 actual instruction records from `store.cpp`
compiled as below. The strings, source metadata, entry point, and module header
are outside this codec; concatenating all fixture rows is **not** a valid
module. IDs and exact records are compiler-output fixtures, not a normative
contract on optimizer or compiler version.

## End-to-end source compilation

From `archstone/ArchML`, with SYCL-capable clang++, matching llc, and SPIRV-Tools:

```sh
python3 -m archml target-compile sycl stdspec/sycl/store.cpp -o /tmp/store.spv
spirv-val --target-env opencl2.2 /tmp/store.spv
spirv-dis --raw-id /tmp/store.spv
```

The provider runs Clang with `-fsycl -fsycl-device-only --no-offloadlib -O2
-emit-llvm -c`, then `llc -mtriple=spirv64v1.2-unknown-unknown -filetype=obj`,
then `spirv-val --target-env opencl2.2`. Overrides are `--compiler`, `--llc`,
and `--spirv-val`. Verified with Clang/LLVM 23.1.5 and SPIRV-Tools 2026.4.
The full emitted module validates; this checks its OpenCL 2.2 SPIR-V
constraints, not complete SYCL conformance or execution on a particular
device. `store.cpp` uses Clang's kernel-entry attribute and a stand-in launch
declaration, so it tests device compilation without a host SYCL runtime.
Actual SYCL applications may need headers and device libraries not supplied by
this provider.

## Evidence

Infobank snapshot at repository revision `a1911ee2e663114bffd6a2804a4096770a17c85e`:

* `.aux/sources-of-truth/infobank/LLVM-Target/SPIRV/SPIRVInstrInfo.td` lines
  157–175, 195–197, 220–225, 264, 303–308, 432–437, and 636–645:
  instruction opcodes and operand shapes.
* `LLVM-Target/SPIRV/SPIRVSymbolicOperands.td` lines 437–469, 702, 769, 825,
  889–892, 1638, and 1713: capability, addressing, memory model, execution
  mode, storage class, function control and memory operand enumerants.
* `LLVM-Target/SPIRV/MCTargetDesc/SPIRVMCCodeEmitter.cpp` lines 75–97 and
  135–143: little-endian operand words, result-type ordering and opcode/count
  header construction.

Independent check: LLVM-generated SPIR-V passed `spirv-val` and its selected
records match the byte fixture and ArchML round trips.

The separate [target IR](../../docs/TargetIR.md) now supports selected variable-length word records, string operands and typed ID roles. The legacy raw codec behavior described above is unchanged; neither API validates complete modules.
