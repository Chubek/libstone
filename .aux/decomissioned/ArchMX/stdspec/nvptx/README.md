# NVPTX textual target

NVPTX is a textual virtual ISA, not a fixed-width hardware encoding.
The functional integration for this target is the external LLVM provider:

```
python3 -m archml target-compile nvptx stdspec/nvptx/integer-baseline.ll -o /tmp/opencode/integer-baseline.ptx
```

Run this command from `archstone/ArchML`. It invokes `llc` with
`-mtriple=nvptx64-nvidia-cuda -mcpu=sm_75 -mattr=+ptx63 -O0
-filetype=asm`. Use `--compiler` to select an alternative compatible `llc`.
The input is LLVM IR, not an ArchML `.arch` description or PTX source.
The output is real PTX assembly for an external NVIDIA toolchain; this
provider neither produces hardware machine code nor validates or runs a GPU
kernel. Toolchain availability is required.

`integer-baseline.ll` is a reusable end-to-end fixture for the provider.
`integer-baseline.ptx` records the equivalent output of LLVM 23.1.5, with
comments and whitespace normalized. It exercises parameter loads, add,
subtract, multiply, shift, xor, unsigned comparison, predicate selection,
global store, and return. Equivalent output from other LLVM versions may use
different registers, whitespace, or instruction selection. The fixture
targets PTX 6.3 and `sm_75`; it is not a comprehensive specification of PTX.

There is deliberately no `root.arch`: the ArchML instruction format requires
binary encodings, and inventing ones for PTX would misrepresent the target.
Its templates are not a PTX parser, assembler, disassembler, module verifier,
or virtual-machine implementation.

## Evidence

The read-only infobank snapshot at revision
`a1911ee2e663114bffd6a2804a4096770a17c85e` includes:

* `LLVM-TD/NVPTXInstrFormats.td:16-24`, where LLVM instructions carry
  `AsmString`; its internal `Inst` field is not a PTX hardware encoding.
* `LLVM-TD/NVPTXInstrInfo.td:283-310,879-908,947-960,1343-1350,
  1393-1412,1634-1656,1939-1950,2451-2453` for emitted arithmetic,
  predicate, memory, and return forms.
* `LLVM-Target/NVPTX/NVPTXAsmPrinter.cpp:806-819` for LLVM's PTX version,
  target, and address-size directives.

The golden was generated locally with the exact provider profile above. No
`ptxas` was installed, so no NVIDIA assembler validation or device execution
has been performed.
