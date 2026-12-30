# Format coverage and boundaries

The profiles are source descriptors, tested with independent fixtures and
source/BFOIR round-trip tests. The table describes implemented
domains, not a claim of exhaustive format-standard conformance.

| Profile family | Implemented | Not yet canonicalized |
|---|---|---|
| ELF32/ELF64 LE/BE | Headers, sections, program headers, symbol tables, REL/RELA, extended section counts, TLS metadata and relocation classification, simple output recipes | General dynamic-tag semantics, extended symbol section indices, RELR, symbol versioning, compression, groups, GOT/PLT synthesis and TLS relaxation |
| PE32/PE64 and COFF32/64 | Sections, long COFF names, symbols with aux-record skipping, ordinary relocations, PE TLS directory and callbacks, COFF TLS contributions | PE import/export/base-relocation directories, COMDAT and auxiliary record semantics, BigObj and overflow relocation counts |
| Mach-O 32/64 LE/BE | Load commands, segment sections, LC_SYMTAB, raw relocation metadata, thread-local variable (TLV) descriptors and pointer arrays | Scattered and paired relocation semantics, dyld bind/rebase/chained fixups, codesigning, export tries |
| FAT Mach-O 32/64 | Big-endian container members | Recursive architecture selection and swapped FAT variants |
| AR | Ordinary physical records including GNU/BSD special records | Long-name resolution, BSD extended name/payload separation, index interpretation, thin-archive external references |
| Tar (ustar) | Recognition and first physical header | Member enumeration, checksum validation, GNU/PAX extensions and complete archive validation |
| Gzip | Recognition and first fixed header | Optional field and trailer validation, decompression, CRC, concatenated members |
| Wasm | Version 1 section framing with bounded ULEB lengths | Linking/reloc custom sections, instruction semantics and full module validation |
| Android DEX (`dex`, `dexbe`) | Standalone versions 035 and 037–040, both byte orders; header and map, ID tables, type lists, class definitions, and ULEB-framed class data | Experimental 041 multi-DEX containers, CompactDex, class-member delta resolution, code, annotations, debug information and encoded values |
| JVM ClassFile (`jvm_class`) | Big-endian majors 45–70; versioned, variable-width constant pool with two-slot Long/Double entries; class header, interfaces, fields, methods and length-prefixed attributes | Constant reference resolution and type checking, modified UTF-8 validation, attribute bodies including `Code`, bytecode verification and class loading |
| XCOFF32/64 | Section headers, ordinary symbol and relocation records | Loader section semantics, auxiliary CSECT metadata, overflow sections |
| ECOFF MIPS LE/BE | File/section layout and raw relocation records | ECOFF symbolic header, external/local symbol and relocation semantics |
| i386 GNU a.out | Header, text/data/bss, nlist and ordinary relocation records | Other vendor/M68k variants and relocation resolution |
| OMF / GOFF | Physical module records/checksum or fixed record framing | Logical segments, symbol tables, fixup/ESD semantics, continuation assembly |
| Intel HEX / S-record | Record fields, checksums, bounded hexadecimal payload decode | Whole-file link/address state, EOF/count constraints and reconstructed sparse address spaces |
| UEFI TE | Stripped PE header, directory metadata and adjusted section coordinates | Loading and applying base relocations |
| UF2 | Block header, magic, payload bounds, flag metadata and physical data | Extension tags, MD5 validation, logical completeness and flash policy |
| Raw | Explicitly selected file bytes | No inferred architecture or ABI |

Opaque bytes remain recoverable for all profiles. Unknown format-specific
semantics are not inferred from a raw integer value. In particular,
`verify` reports structural validation of the implemented descriptor,
not exhaustive validation of the binary ABI.

- **DEX:** `classes` names are the stored MUTF-8 descriptor bytes. The
  `class_data` rows expose the four list counts and check the framing of
  encoded fields and methods. String ordering, declared UTF-16 lengths,
  checksum, signature, and full map/data cross-reference consistency are
  outside structural verification. DEX 041 changes header and offset semantics
  and is rejected.
- **JVM:** `constant_pool` rows retain the tag and payload bytes in wire
  order. The physical row numbers are zero-based; compute JVM pool indices
  starting at one and advancing by each row's `slots`. Reference operands
  and member/attribute name indices are checked against the declared pool
  range. Attribute payloads are preserved independently of their names.
  The probe distinguishes CAFEBABE class files from conventional FAT Mach-O
  CPU headers using the version and first constant-pool header.

Cross-format conversion is rejected rather than silently dropping metadata.
Same-format exact copy, same-size edits, generic layout construction and
four ELF text-object recipes are implemented; general canonical model to
arbitrary format rewriting is not. Full relocation semantics remain the
responsibility of ObjChain and EDIR/GED integrations. Native JIT
optimization, complete generated C handlers, Tria/NeoTMG-generated parsing,
LibProof proof discharge, complete DWARF/CodeView metadata and migration of
every existing binary consumer are not part of this version.

## Thread-local storage

- **ELF:** `tls=1` identifies `SHF_TLS` sections, `STT_TLS` symbols and
  `PT_TLS` segments. `tls_zero_fill` is the difference between the segment's
  memory and file extents. A TLS symbol's `value` is section-relative in a
  relocatable object and template-relative in a linked image. `tls_dynamic`
  exposes `DF_STATIC_TLS`, `DT_TLSDESC_PLT`, `DT_TLSDESC_GOT`, and the
  PowerPC64 `DT_PPC64_OPT` TLS bit, including without section headers.
  The `tls_reloc` codes are 0 (unclassified), 1 (local exec), 2 (initial
  exec), 3 (general dynamic), 4 (local dynamic), 5 (TLSDESC reference),
  6 (TLSDESC call), 7 (dynamic TLSDESC), 8 (module ID), 9 (DTP-relative
  offset), 10 (TP-relative offset), 11 (other TLSDESC marker), and 12 (other
  TLS model marker). Coverage includes common relocations on x86, Arm,
  AArch64 LP64, RISC-V, LoongArch, PowerPC, s390, SPARC and MIPS (primary
  relocation only in packed MIPS64 records). REL/RELA classification uses
  section tables; the reader does not infer a final model from linker
  relaxation or apply TLS relocations.
- **Mach-O:** `tls_kind` identifies regular template data (1), zero-fill (2),
  TLV descriptors (3), TLV pointers (4), and initialization function
  pointers (5). `tlv_descriptors` exposes the wire thunk, key, and template
  offset; `tlv_pointers` exposes raw pointer words. `tlv_reference` marks
  x86 and Arm64 TLV relocation types. The file values may still need
  relocation, binding, or chained fixups from the linker or dyld.
- **COFF/PE:** `.tls` and `.tls$...` short section names mark template
  contributions; `.CRT$XL...` marks COFF callback contributions.
  `section_relative` identifies `SECREL` forms, which can also be used for
  non-TLS data. The PE directory exposes template VAs, zero-fill, alignment
  code, index VA, and callback-array VA, plus the file-backed callback entries.
  Callback addresses are reported as stored and are never invoked.

The loader owns the live ELF dynamic thread vector, Mach-O thread-specific
keys, and Windows TEB TLS vector. ArchBFO reads the on-disk inputs to those
mechanisms; it does not allocate per-thread blocks, resolve descriptor
functions, run TLS initializers, or implement emulated TLS.

## Primary references

- GNU BFD: https://www.sourceware.org/binutils/docs/bfd.html
- Microsoft PE/COFF: https://learn.microsoft.com/en-us/windows/win32/debug/pe-format
- IBM XCOFF: https://www.ibm.com/docs/en/aix/7.2.0?topic=formats-xcoff-object-file-format
- UF2: https://github.com/microsoft/uf2
- Android DEX format: https://source.android.com/docs/core/runtime/dex-format
- JVM ClassFile, Java SE 26 JVMS chapter 4: https://docs.oracle.com/javase/specs/jvms/se26/html/jvms-4.html
- UEFI TE structures: https://github.com/tianocore/edk2/blob/master/MdePkg/Include/IndustryStandard/PeImage.h
- GOFF physical record specification: https://publibz.boulder.ibm.com/epubs/pdf/iea2b221.pdf
- GNU a.out definitions: system GNU `a.out.h` and 32-bit on-disk fields.
- TLS model and runtime overview: `.aux/sources-of-truth/toolchain/thread-local-storage.txt`.

## Test entry points

`make check` builds the actual CLI and C ABI, generates independent binary
fixtures, compares source and BFOIR interpretation, compares the scalar
and Simdette search paths, checks relocation extremes and randomized
malformed inputs, and uses the GNU object utilities and linker as independent
oracles. It also compiles a native generated header, invokes the actual
C ABI provider table, and checks inspect-only DynLOAD interface extraction.
Focused archive, legacy object, firmware and record-format regressions also run
through the shared check script. The optional integration program exercises real GED/EDIR and ObjChain when
linked with their libraries.

Run the focused managed-format tests from the repository root with
`python3 archstone/ArchBFO/tests/dex_jvm.py archstone/ArchBFO/build/archbfo`.
