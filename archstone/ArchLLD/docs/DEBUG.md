# Yellowstone DWARF provider

ArchLLD's native AMD64 ELF64 linker preserves supported input DWARF by
default when the Yellowstone provider is enabled. `LinkOptions::preserve_debug`
can be set to false to explicitly strip nonallocated debug metadata. A
provider-disabled build rejects requested preservation on debug inputs instead
of returning fictitious source information. `debug_available()` identifies
whether Yellowstone is compiled in.

## SDK

```cpp
#include <archlld/debug.hpp>

// image is the linked image's bytes (not a process memory dump).
auto report = archlld::inspect_debug(image);
if (auto row = archlld::lookup_source(report, linked_virtual_address)) {
    // row->file, row->directory, row->line, row->column,
    // row->begin and row->end describe a half-open linked range.
}
```

This invokes Yellowstone's actual `qdwarf::inspect` (which uses qBFD for the
object container). Results own their strings. The source ranges retain DWARF
sequence order, do not cross sequence terminators and select the last row
at equal addresses before an address advance, just like qdwarf. File and
directory names are as encoded in DWARF; no recorded source paths are opened
and no external debug files are fetched. Escaping names when rendering them
is the caller's responsibility. The provider reports compilation/type unit
headers and line mappings, not DIE trees, inline call stacks, variables or
unwind rules. DWARF lookup accepts linked virtual addresses; apply an actual
runtime load bias separately if needed.

## Native preservation

The linker merges supported uncompressed nonallocated `.debug_*` section
contributions in deterministic selected-object order, appends the debug data
and a real ELF section-name string table and section-header table after the
loadable image, and applies explicit AMD64 `R_X86_64_64`, `R_X86_64_32` and
`R_X86_64_32S` relocation records. Relocations referring to retained code or
data use the final linked virtual address; those referring to a debug
section use the contribution's final section-relative offset. References
to the same section at different input origins remain distinct. All writes
are bounded by their originating contribution and overlapping relocations
are rejected. Debug metadata does not change allocated section positions or
load segment sizes and receives no loadable segment of its own. The result
is parsed using ArchBFO and Yellowstone before publication. This includes
normal GNU compiler-generated DWARF 4/5 line tables and multiple independent
compilation units; the test also compares source mappings with GNU addr2line.

The supported native profile deliberately rejects compressed, split, indexed, grouped
or allocated debug sections, unsupported relocation recipes and debug
references to garbage-collected sections. Disable debug preservation for
such inputs, or produce compatible debug data. No claim is made that DWARF
DIE bodies and every exotic DWARF feature are valid; qdwarf currently validates
unit headers and line programs, not arbitrary DIE content. There is no
separate-debug-file generation, dSYM/PDB synthesis, `.debug_names` index
reconstruction, or complete debugger integration. GCC/Clang options emitting
uncompressed conventional DWARF are recommended for this profile.
