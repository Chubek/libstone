# Native AMD64 executable link SDK

`archlld::link(registry, inputs, options)` takes owned named byte arrays; there
is no filesystem search, subprocess, system linker or implicit library
resolution. Supply the actual ArchBFO ELF64LE and AR descriptors, e.g.
`archbfo::load_catalog("../ArchBFO/formats")`. The C++20 result owns the image,
entry, resolved symbols, section placements, load segment bounds and
permissions, exact relocation inputs/encoded values and cross-input dependency
edges. An exception means no image was returned or published.

## Native profile

- Linux AMD64 ELF64 little-endian ET_REL input. Strong definitions override
  commons and weak definitions, duplicate strong definitions fail. Commons
  coalesce maximum size and alignment; named local symbols are scoped by
  input and symbol-table/index, never inserted into global lookup.
- ELF symbol and relocation tables are consumed from ArchBFO normalized
  entities, not independently decoded here. RELA types R_X86_64_64,
  PC32, 32, 32S use ArchBFO's checked relocation evaluator. PLT32 is
  permitted only under closed static linking and resolves as PC32. NONE
  does nothing. Unsupported referenced symbols, relocation kinds, overlap,
  out-of-section writes and overflow fail closed.
- AR static objects are extracted on strong unresolved names, in archive/member
  order with repeat scans until no new member is demanded. Weak undefined
  symbols do not trigger extraction. GNU long-name and BSD inline-name members
  are supported, archive symbol indexes are skipped; thin archives and
  non-ELF payload members are rejected. Unneeded members are parsed/validated,
  but never included in the output.
- Uses page-separated RX, R and RW mappings and a distinct read-only header
  mapping. Entry must be inside an executable section. GNU_STACK is
  non-executable. W+X input, TLS, compressed allocated sections, COMDAT,
  unsupported section types and alignments above 4096 fail closed.
- The only accepted allocated ELF notes are exactly encoded, read-only
  `.note.gnu.property` notes containing GNU x86 `FEATURE_2_USED` and/or
  `ISA_1_USED` informational 32-bit properties. These bytes are retained in
  the read-only load mapping, but are **not merged or advertised via PT_NOTE
  or PT_GNU_PROPERTY**. They do not impose loader requirements. Notes with
  required ISA, IBT/SHSTK, unknown properties, duplicate properties, malformed
  encoding or relocations into the note are rejected; ArchLLD does not claim
  GNU property enforcement or general note support.
- Layout is deterministic in input order and section-index order within each
  permission group. Explicit section_order prioritizes named sections within
  each permission group, maintaining stable order among ties. section_alignment
  raises named sections' minimum alignments; retain_sections specifies roots.
  Invalid/unknown policy names reject. NOBITS storage is
  materialized as deterministic zeros; large images are bounded by the
  configured file limit. Segment metadata is independently checked by
  decoding the emitted ELF using ArchBFO.
- No dynamic linker, PIE, GOT, TLS, group/comdat resolution, relaxation,
  linker scripts, unwind registration, host ABI startup, libc or shared
  object emission. Init/fini arrays remain raw allocated bytes, not invoked by
  the linker. SDK symbols/sections remain available in the returned result.
  With the optional Yellowstone debug provider, supported nonallocated DWARF
  sections can be retained; see the debug provider's documented profile.
- `relocatable=true` validates and preserves **one existing object exactly**;
  partial linking multiple relocatables is not yet implemented. Optional section GC conservatively roots every allocated non-code section,
  every global/weak definition, GNU_RETAIN, and explicit retained/aligned/
  ordered sections. It closes the live set over actual relocation targets,
  following scoped locals and winning global definitions. Only disconnected
  local code is discarded, with separate SDK discard facts. Thus address-
  taken code and unwind-referenced code remain. This is section GC, not a proof
  of arbitrary hand-written hidden address references: inputs must express
  cross-section references with relocations. This tool
  neither silently runs a host linker nor drops unknown allocated data.

Build/run the regression fixture on Linux AMD64 with GNU assembler and ar
(the assembler is only a test oracle):

```sh
cmake -S . -B /tmp/archlld-build -DARCHLLD_WITH_EXTENS1BL=OFF
cmake --build /tmp/archlld-build --target archlld_link_test
ctest --test-dir /tmp/archlld-build -R '^archlld-link$' --output-on-failure
```

The test assembles objects, extracts a demanded archive member, resolves
a common symbol and a weak undefined symbol, executes the generated native
image, compares repeat output for exact equality, checks hard failures, and exercises conservative GC, address-taken retention, exported roots, explicit section ordering and alignment.

## Fine-grained incremental SDK

`incremental_link(registry, inputs, options, cache)` uses the same native
link algorithm and output verification as `link`. `LinkCache` supplies
load/save callbacks for immutable byte records keyed by a versioned SHA-256
digest. The SDK assumes these callbacks provide trusted local cache records;
they are not an untrusted object-file input mechanism. Parsed ArchBFO
metadata/entity records are retained independently for objects, archive
containers and members. The original object bytes remain authoritative for
payloads. Global analysis is recomputed; unchanged resolved section fragments
are verified against current raw bytes and relocation values before reuse.

The result's `cache` data reports actual parse hits/misses and fragment
hits/misses. The session SDK implements the callbacks with ZethaDB-backed
immutable artifacts (see SESSIONS.md). Supported same-size edits preserve
layout under identical selection/order/alignment, and differently sized edits
recompute placement and all affected relocations. The regression test
compares fresh versus incremental images exactly after both an object edit
and a symbol address shift, and verifies that the dependent caller fragment
is rebuilt when its encoded relocation changes.
