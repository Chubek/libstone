# SPIR-V selected core instruction codec

`root.arch` describes 70 selected SPIR-V 1.0 core **instruction forms**,
covering selected types, constants, memory, functions, arithmetic, comparisons,
logical/bitwise operations, vector operations and control flow. Each encoding
has a fixed word count from one through six. This is a raw instruction codec,
not a SPIR-V module parser, validator, linker, compiler or execution engine.
No ABI or instruction semantics are provided.

The fixed operand lists are intentionally narrower than the SPIR-V grammar:
`OpTypeFunction` has no parameter types, `OpLoad` and `OpStore` have no memory
access operands, `OpVariable` has no initializer, `OpBranchConditional` has no
branch weights, `OpAccessChain` and `OpInBoundsAccessChain` have exactly one
index, and `OpConstant` has one literal word. There is no representation of
strings, headers, arbitrary extra operands, most instructions, or other forms
with the same opcode. `OpTypeFloat` is the two-operand 1.0 form.

All words, including IDs, literals, masks and enumerants, are unsigned 32-bit
values. Assembly uses mnemonic-first binary order: for example
`OpIAdd %7 %53 %257 %65539` is result type, result ID, operand 1, operand 2.
This is **not** SPIR-V's usual `%53 = OpIAdd %7 %257 %65539` syntax. IDs use a
`%` prefix and decimal or `0x` numbers; enumerants and masks are numeric. Zero
and other bit patterns that would be invalid in a module are accepted.
`OpMemoryModel 2 2` encodes Physical64/OpenCL, but this alone says nothing
about a module's validity or suitability for SYCL.

The first word has the 16-bit opcode in its low half and the word count in
its high half; all words are little endian. Prefix-disjoint mixed-width
decoding allows `asm-program`/`dis-program` to process concatenated *raw*
instruction encodings. Do not feed a complete `.spv` module to those commands:
its five-word header and potentially unsupported instructions are outside
this specification. Endianness swapping, ID bounds and uniqueness, type
checking, capability/environment restrictions, structured control flow,
module ordering, and semantic validity are not checked. Use SPIR-V Tools or
an appropriate toolchain to construct and validate complete modules.

From `archstone/ArchML`:

```sh
python3 -m archml compile stdspec/spir-v/root.arch -o /tmp/opencode/spirv.archdb
python3 -m archml asm /tmp/opencode/spirv.archdb 'OpIAdd %7 %53 %257 %65539'
python3 -m unittest discover -s stdspec/spir-v -p 'test_*.py'
```

`encoding-golden.tsv` uses `hex bytes<TAB>ArchML assembly` with one fixture
per covered instruction. Fixtures were independently assembled using
`spirv-as --target-env spv1.0 --preserve-numeric-ids` (SPIRV-Tools
v2026.4.rc2-0-gef96ed763), extracting the final instruction after the 20-byte
module header; the constant example additionally declares its type first.
The assembler accepts isolated instructions, so these golden examples are not
claimed to be valid complete modules. Tests cover each fixture, mixed-width
programs, malformed/truncated input, unsigned bounds, and the generated C99
codec. When SPIR-V Tools are installed, a separate Physical64/OpenCL module
is assembled and validated externally; its instruction bytes are compared to
the ArchML raw stream after removing the header. The C99 API supports up to
64-bit operands; these operands are 32-bit.

## Evidence

The local read-only infobank snapshot at repository revision
`a1911ee2e663114bffd6a2804a4096770a17c85e` provides:

* `.aux/sources-of-truth/infobank/LLVM-Target/SPIRV/MCTargetDesc/SPIRVMCCodeEmitter.cpp:59-104,111-143`
  for operand ordering, little-endian word emission and first-word construction.
* `.aux/sources-of-truth/infobank/LLVM-Target/SPIRV/SPIRVInstrInfo.td:30-37,86-98,157-177,183-198,219-225,229-246,257-265,270-274,301-310,457-459,471-505,539-546,577-595,629-647,713-716`
  for the selected instruction classes, operand shapes and opcode values.
* `.aux/sources-of-truth/infobank/LLVM-Target/SPIRV/SPIRVSymbolicOperands.td:434,702,768,891,1578,1632-1640`
  for representative fixture enumerants.

`words5.arch` is an importable module relative to this root, but imports are
relative to the importing file; it is not a sibling-directory library API.
Profiles such as SYCL must not assume that importing this file validates their
environment or means the entire SPIR-V language is covered.

The separate [target IR](../../docs/TargetIR.md) now supports selected variable-length word records, string operands and typed ID roles. The legacy raw codec behavior described above is unchanged; neither API validates complete modules.
