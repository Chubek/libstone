# Native compiler integration for Cephyr

The compiler front end can retain typed C scalar values and effects through the
new checked Typed TAC backend adapter, rather than reducing everything to a
word before the semantic checks. The generated backend still owns ABI,
register allocation, stack frames, arithmetic/legalization and control flow.
See `examples/c_scalar_native.c` for a native SDK client with external calls,
conversions and a memory store. Use the actual target's generated
`TypedTACBackend.h` and libraries, not a foreign ABI.

## Object and executable pipeline

`native-object` accepts a verified canonical MachineIR program (or stdin) and
an explicit generated backend. The ArchASM path checks the backend's advertised
target against the requested architecture and ABI. There is no implicit host
assembler or compiler delegation. For example:

```sh
archbe native-object module.mir --backend ./generated/build/archml-backend \
    --assembler /path/to/archasm --assembler-flavor archasm --target AMD64 -o module.o
archbe native-link module.o start.o --linker /path/to/archlld \
    --linker-flavor archlld --target AMD64 --formats /path/to/archbfo/formats -o program
```

A client using the generated C library can instead send its emitted GAS text
through `native-assemble`, or the Python API `assemble_gas`:

```sh
archbe native-assemble module.s --target AArch64 \
    --assembler /path/to/archasm -o module.o
```

Both routes select the exact reviewed GAS profile, disable QMR during assembly
of already-generated code, preserve import and external data declarations,
validate the output ELF and publish it atomically. The bridge only normalizes
ArchBE's exact stack-note and RISC-V non-relaxation/ISA administrative directives;
it rejects unsupported options instead of silently ignoring them. ArchASM
uses the ArchML codec wherever its forms suffice and reviewed supplemental
encodings for the missing scalar and relocation-bearing GAS forms. Supplements
are deliberately not represented as full ArchML TargetIR operations.

The native ArchLLD path verifies its own link proof before publishing the
AMD64 executable. Existing explicitly configured Clang/GNU RV64IM assembly
and LLD links remain available for compatibility, not as fallback. AArch64 and
RV64 cross links in the integration test use independent GNU cross-linkers
and execute the resulting freestanding binaries with QEMU. The objects in
those tests are produced by ArchASM, not GNU as.

## Verified target/ABI scope

| Provider | ArchASM object route | Link in test |
| --- | --- | --- |
| AMD64 / SysVAMD64 | ELF64 | ArchLLD, proof replay, Linux execution |
| AArch64 / AAPCS64 | ELF64 | cross-link oracle, QEMU execution |
| RISCV64IM / LP64 | ELF64 | cross-link oracle, QEMU execution |
| RISCV64 / LP64 | ELF64 | cross-link oracle, QEMU with M disabled |

This matrix establishes a practical initial native back end for Cephyr, not a
claim that every ArchML architecture has a complete native C ABI. VM/shader
profiles require their own container/IR lowerings; other CPU ABIs require
independently reviewed providers. The reviewed GAS supplement does not imply
full hardware instruction-set coverage, inline assembly acceptance, arbitrary
PIC/TLS/GOT relocations or complete variadic/aggregate C ABI conformance.

## Running the integration

```sh
export PYTHONPATH="$PWD/archstone/ArchBE:$PWD/archstone/ArchML"
export ARCHBE_TEST_ARCHASM=/path/to/archasm ARCHBE_TEST_ARCHLLD=/path/to/archlld
# With GNU cross-binutils and QEMU user-mode installed:
export ARCHBE_REQUIRE_CROSS=1
python3 -B -m unittest discover -s archstone/ArchBE/tests -p test_cephyr_backend_pipeline.py -v
```
