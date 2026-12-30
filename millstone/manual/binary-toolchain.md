# Binary toolchain kernels

120 bounded static-inline C11 modules. The APIs use caller-owned memory and borrowed input unless explicitly documented otherwise. They require no implementation macros. Integer operations reject out-of-range fields except modulo-64 relocation expression evaluation. Functions returning int generally return 1 for accepted inputs and 0 on rejection; symbol resolution returns -1 for duplicate strong definitions. Output may be partially written on error unless a function explicitly guarantees validation before writing.

These primitives are intended for composition into ObjChain. They do not form a complete linker or full readers/writers for every listed format. The architecture relocators cover selected scalar relocations and AArch64 branch fields. Format kernels operate on the indicated records, not all format extensions. DWARF support is limited to record envelopes, selected operations and range queries. The JIT memory kernel delegates protection to the caller callback; incremental and parallel kernels supply cache comparison, range and partition primitives. The LTO and link plugin kernels define callback interfaces and do not implement a compiler or dynamically load plugins.

Run `make check-binary-toolchain` or compile `tests/test-binary-toolchain.c` with `-std=c11 -I kernels`. The table lists every module and its current supported operation.

| Header | Operation | Dependencies |
|---|---|---|
| `mulib-binspan.h` | Checked range and addition | None |
| `mulib-bincursor.h` | Endian integer cursor | binspan |
| `mulib-binview.h` | Borrowed binary slices | binspan |
| `mulib-binalign.h` | Power-of-two alignment | None |
| `mulib-binpatch.h` | Checked nonoverlapping batch patch (source must not alias destination) | binspan |
| `mulib-binlayout.h` | Sequential aligned placement | binalign |
| `mulib-binstream.h` | Exact callback streaming | None |
| `mulib-leb128.h` | Unsigned and signed LEB128 | None |
| `mulib-bitpack.h` | Insert a bounded bit field | None |
| `mulib-strtab.h` | Bounded deduplicating string table | None |
| `mulib-objtarget.h` | Target format and machine validation | None |
| `mulib-objsection.h` | Section extent validation | None |
| `mulib-objsegment.h` | Load segment extent validation | None |
| `mulib-objfragment.h` | Fragment range validation | objsection, binspan |
| `mulib-objatom.h` | Named fragment containment | objfragment |
| `mulib-symbinding.h` | Symbol precedence (undefined, weak, common, strong) | None |
| `mulib-symvisibility.h` | ELF visibility propagation | None |
| `mulib-objmodel.h` | Borrowed common model and validation | objtarget, objsection |
| `mulib-symresolve.h` | Resolve named globals by binding | objmodel, symbinding |
| `mulib-objvalidate.h` | Check relocation fields against section bounds | objmodel |
| `mulib-objmerge.h` | Rebase symbol and relocation indices for concatenation | objmodel |
| `mulib-objtransform.h` | Remap section indices | objmodel |
| `mulib-objgraph.h` | Directed dependency reachability | None |
| `mulib-symversion.h` | Explicit version matching | None |
| `mulib-symalias.h` | Alias chain resolution | None |
| `mulib-symindex.h` | Sorted name lookup | None |
| `mulib-symintern.h` | Symbol interning | strtab |
| `mulib-symmangle.h` | Itanium source-name encoding without types | None |
| `mulib-symdemangle.h` | Decode Itanium unqualified source names | None |
| `mulib-symexport.h` | Filter defined externally visible symbols | objmodel |
| `mulib-relocdesc.h` | Scalar relocation descriptor | None |
| `mulib-relocexpr.h` | Evaluate modulo-64 ABS, PC and base-relative expressions | None |
| `mulib-reloccheck.h` | Signed and unsigned field range | None |
| `mulib-relocfield.h` | Checked endian scalar patch and scaling | relocdesc, reloccheck |
| `mulib-relocpair.h` | RISC-V rounded HI20 and LO12 split | None |
| `mulib-relocamd64.h` | Selected ELF scalar relocations (unsupported type rejected) | relocfield, relocexpr |
| `mulib-reloci386.h` | Selected ELF scalar relocations (unsupported type rejected) | relocfield, relocexpr |
| `mulib-relocaarch64.h` | Selected ELF scalar relocations (unsupported type rejected) | relocfield, relocexpr |
| `mulib-relocarm.h` | Selected ELF scalar relocations (unsupported type rejected) | relocfield, relocexpr |
| `mulib-relocriscv.h` | Selected ELF scalar relocations (unsupported type rejected) | relocfield, relocexpr |
| `mulib-elf32.h` | ELF header validation and multi-section ET_REL RELA serialization | objmodel, binalign, binlayout |
| `mulib-elf64.h` | ELF header validation and multi-section ET_REL RELA serialization | objmodel, binalign, binlayout |
| `mulib-elfphdr.h` | ELF64 little-endian program header serialization | objsegment |
| `mulib-elfdynamic.h` | ELF64 dynamic entry serialization | None |
| `mulib-elfhash.h` | System V ELF symbol hash | None |
| `mulib-gnuhash.h` | GNU ELF symbol hash | None |
| `mulib-elfversion.h` | Decode version index and hidden flag | None |
| `mulib-elfnote.h` | Read next ELF note in specified endianness (4-byte alignment) | bincursor, binview, binalign |
| `mulib-elfrelr.h` | Decode RELR words into relocation addresses | None |
| `mulib-elfcompress.h` | Read ELF compressed-section headers (payload decompression supplied by caller) | bincursor |
| `mulib-coffreloc.h` | Ordinary COFF relocation record reader | bincursor |
| `mulib-coffsymbol.h` | Read ordinary COFF symbol name (inline or string table) | None |
| `mulib-coffbigobj.h` | Validate bigobj signature class ID and read section count | None |
| `mulib-pebuilder.h` | Compute aligned PE section raw and virtual extents | binalign |
| `mulib-peimports.h` | Decode PE32 or PE32+ ordinal thunk | None |
| `mulib-peexports.h` | Validate named export ordinal index | None |
| `mulib-macholoadcmd.h` | Read bounded Mach-O load command | bincursor, binview |
| `mulib-machoreloc.h` | Decode nonscattered little-endian Mach-O relocation | None |
| `mulib-machofat.h` | Read big-endian universal binary slice (fat32 or fat64) | bincursor, binview |
| `mulib-wasmobj.h` | Read Wasm section envelope with unsigned LEB size | bincursor, binview, leb128 |
| `mulib-ar.h` | Ordinary Unix ar iteration and fixed header writing | bincursor, binview, binspan |
| `mulib-arthin.h` | Detect GNU thin archive and resolve a safe relative member spelling | None |
| `mulib-arindex.h` | GNU 32-bit archive symbol index lookup | bincursor |
| `mulib-ranlib.h` | Encode GNU 32-bit archive index from names and member offsets | arindex |
| `mulib-arselect.h` | Find first unselected archive member defining unresolved symbol | None |
| `mulib-libgroup.h` | Iterate archive group callbacks to convergence with budget | None |
| `mulib-libresolve.h` | Construct a conventional static or shared library basename | None |
| `mulib-soname.h` | Match a shared library basename with optional numeric suffix | None |
| `mulib-implib.h` | Parse COFF short import object header and payload | binview |
| `mulib-libdeps.h` | Transitive shared library dependency reachability | objgraph |
| `mulib-linklayout.h` | Aligned output section placement with maximum extent | binlayout |
| `mulib-linkregion.h` | Allocate bounded aligned MEMORY region space | binalign |
| `mulib-linkaddress.h` | Translate VMA into LMA within a region | None |
| `mulib-linkexpr.h` | Checked unsigned binary linker expression operator | None |
| `mulib-linkwildcard.h` | Glob matching for section names (* and ?) | None |
| `mulib-linkorder.h` | Stable sort indices by explicit priority | None |
| `mulib-linkconstraints.h` | Check address range, alignment and forbidden overlaps | None |
| `mulib-linkoverlay.h` | Compute maximum VMA footprint and consecutive LMA offsets | None |
| `mulib-linkmap.h` | Emit a single deterministic map entry | None |
| `mulib-linkassert.h` | Assert link-time numeric condition with diagnostic | None |
| `mulib-got.h` | Assign stable GOT entry offsets by symbol ID | None |
| `mulib-plt.h` | AMD64 eager PLT jump through RIP-relative GOT slot | reloccheck |
| `mulib-dynsym.h` | Serialize ELF64 dynamic symbol entry | None |
| `mulib-dynreloc.h` | Serialize ELF64 RELA entries | None |
| `mulib-lazybind.h` | Resolve and populate caller-owned lazy binding slots (serialized caller) | None |
| `mulib-linktls.h` | Layout static TLS blocks with alignment | binlayout |
| `mulib-tlsdesc.h` | Serialize a 64-bit TLS descriptor pair | None |
| `mulib-ifunc.h` | Invoke explicitly supplied indirect function resolver | None |
| `mulib-initarray.h` | Run trusted constructor or destructor callbacks in order | None |
| `mulib-relro.h` | Compute full-page protectable interior of a relocated range | binalign |
| `mulib-comdat.h` | Select first prevailing COMDAT signature (ELF ANY policy) | None |
| `mulib-sectiongc.h` | Mark sections reachable from supplied roots | objgraph |
| `mulib-icf.h` | Find equal relocation-free code bodies (caller determines eligibility) | binview |
| `mulib-constmerge.h` | Find an identical constant at an aligned pool offset | None |
| `mulib-stringmerge.h` | Find a string suffix in a NUL-terminated string pool | None |
| `mulib-relax.h` | Bounded fixed-point relaxation callback | None |
| `mulib-branchrange.h` | Check signed scaled branch displacement | reloccheck |
| `mulib-thunk.h` | AMD64 absolute indirect jump thunk (14 bytes) | None |
| `mulib-veneer.h` | AArch64 absolute veneer using x16 and literal load | None |
| `mulib-lto.h` | Versioned callback for compiler-supplied LTO transformation | binview |
| `mulib-dwarf.h` | Read DWARF 32/64 initial unit length and bounded payload | bincursor, binview |
| `mulib-dwarfdie.h` | Read a DIE abbreviation code (zero closes sibling list) | bincursor, leb128 |
| `mulib-dwarfabbrev.h` | Read abbreviation header and child flag | dwarfdie |
| `mulib-dwarfline.h` | DWARF special-opcode line/address register advance | None |
| `mulib-dwarfexpr.h` | Evaluate bounded DWARF literal, constu, plus, minus and stack-value subset | leb128 |
| `mulib-dwarfrange.h` | Lookup address in half-open range table | None |
| `mulib-ehframe.h` | Read .eh_frame CIE/FDE record envelope (DWARF32) | bincursor, binview |
| `mulib-cfi.h` | Apply primary DW_CFA_advance_loc instruction | None |
| `mulib-unwind.h` | Walk frame chain through trusted bounded memory callback | None |
| `mulib-codeview.h` | Read length-prefixed CodeView record and kind | bincursor, binview |
| `mulib-linkdigest.h` | Deterministic FNV-1a 64-bit change fingerprint (not cryptographic) | None |
| `mulib-linkcache.h` | Byte-exact cached input comparison (digest is prefilter only) | binview, linkdigest |
| `mulib-linkdirty.h` | Propagate dirty state along dependent edges | objgraph |
| `mulib-linkslots.h` | Fit incremental content into an existing address reservation | None |
| `mulib-linkdelta.h` | Find next contiguous changed byte span in equal-length images | None |
| `mulib-linkparallel.h` | Deterministically partition independent jobs among workers | None |
| `mulib-jitlink.h` | Patch resolved AMD64 relocation fields in JIT image | relocamd64 |
| `mulib-jitmemory.h` | Executable page state transition via caller platform callback | None |
| `mulib-jitsymbol.h` | Lookup caller-managed runtime symbol registrations | None |
| `mulib-linkplugin.h` | Versioned synchronous link extension callback | objmodel |

The ELF32/ELF64 writers accept a common object model and emit little-endian ET_REL with section headers, PROGBITS/NOBITS, symbols and RELA records. They reject mixed initialized and uninitialized bytes in one section, extended indexes, unsupported targets and out-of-range fields. Section flags are raw ELF flags; no format translation or executable generation is implied.

For the complementary assembler-source, runtime ELF and static/dynamic thread storage kernels, see [Assembler, linker and loader kernels](assembler-linker-loader.md).
