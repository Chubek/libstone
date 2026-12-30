# Format coverage and boundaries

All 28 profiles are source descriptors, tested with independent struct-packed
fixtures and source/BFOIR round-trip tests. The table describes implemented
domains, not a claim of exhaustive format-standard conformance.

| Profile family | Implemented | Not yet canonicalized |
|---|---|---|
| ELF32/ELF64 LE/BE | Headers, sections, program headers, symbol tables, REL/RELA, extended section counts, simple output recipes | Dynamic tag semantics, extended symbol section-index companion tables, RELR, symbol versioning, compression, groups, TLS/GOT/PLT/relaxation |
| PE32/PE64 and COFF32/64 | Section tables, long COFF names, symbols including aux-record skipping, ordinary relocations | PE import/export/base-relocation directories, COMDAT and auxiliary record semantics, BigObj and overflow relocation counts |
| Mach-O 32/64 LE/BE | Load commands, segment sections, LC_SYMTAB, raw relocation metadata | Scattered and paired relocation semantics, dyld bind/rebase/chained fixups, codesigning, export tries |
| FAT Mach-O 32/64 | Big-endian container members | Recursive architecture selection and swapped FAT variants |
| AR | Ordinary physical records including GNU/BSD special records | Long-name resolution, BSD extended name/payload separation, index interpretation, thin-archive external references |
| Wasm | Version 1 section framing with bounded ULEB lengths | Linking/reloc custom sections, instruction semantics and full module validation |
| XCOFF32/64 | Section headers, ordinary symbol and relocation records | Loader section semantics, auxiliary CSECT metadata, overflow sections |
| ECOFF MIPS LE/BE | File/section layout | ECOFF symbolic header, external/local symbol and relocation semantics |
| i386 GNU a.out | Header, text/data/bss, nlist and ordinary relocation records | Other vendor/M68k variants and relocation resolution |
| OMF / GOFF | Physical module records/checksum or fixed record framing | Logical segments, symbol tables, fixup/ESD semantics, continuation assembly |
| Intel HEX / S-record | Record fields, checksums, bounded hexadecimal payload decode | Whole-file link/address state, EOF/count constraints and reconstructed sparse address spaces |
| UEFI TE | Stripped PE header and adjusted section coordinates | Loading, base relocation directories |
| UF2 | Block header, magic, payload bounds and physical data | Extension tags, MD5, logical completeness and flash policy |
| Raw | Explicitly selected file bytes | No inferred architecture or ABI |

Opaque bytes remain recoverable for all profiles. Unknown format-specific
semantics are not inferred from a raw integer value. In particular,
`verify` reports structural validation of the implemented descriptor,
not exhaustive validation of the binary ABI.

Cross-format conversion is rejected rather than silently dropping metadata.
Same-format exact copy, same-size edits, generic layout construction and
four ELF text-object recipes are implemented; general canonical model to
arbitrary format rewriting is not. Full relocation semantics remain the
responsibility of ObjChain and EDIR/GED integrations. Native JIT
optimization, complete generated C handlers, Tria/NeoTMG-generated parsing,
LibProof proof discharge, complete DWARF/CodeView metadata and migration of
every existing binary consumer are not part of this version.

## Primary references

- GNU BFD: https://www.sourceware.org/binutils/docs/bfd.html
- Microsoft PE/COFF: https://learn.microsoft.com/en-us/windows/win32/debug/pe-format
- IBM XCOFF: https://www.ibm.com/docs/en/aix/7.2.0?topic=formats-xcoff-object-file-format
- UF2: https://github.com/microsoft/uf2
- UEFI TE structures: https://github.com/tianocore/edk2/blob/master/MdePkg/Include/IndustryStandard/PeImage.h
- OMF: https://refspecs.linuxfoundation.org/elf/elfspec.pdf
- GOFF physical record specification: https://publibz.boulder.ibm.com/epubs/pdf/iea2b221.pdf
- GNU a.out definitions: system GNU `a.out.h` and 32-bit on-disk fields.

## Test entry points

`make check` builds the actual CLI and C ABI, generates independent binary
fixtures, compares source and BFOIR interpretation, compares the scalar
and Simdette search paths, checks relocation extremes and randomized
malformed inputs, and uses the GNU object utilities and linker as independent
oracles. It also compiles a native generated header, invokes the actual
C ABI provider table, and checks inspect-only DynLOAD interface extraction.
The optional integration program exercises real GED/EDIR and ObjChain when
linked with their libraries.
