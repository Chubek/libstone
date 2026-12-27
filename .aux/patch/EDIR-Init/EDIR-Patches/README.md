# Novostone EDIR patch series

Encoding Description Intermediate Representation, implemented at
`novostone/EDIR`. EDIR is the validated, architecture-independent
bidirectional description and reference codec layer intended for the
future Sandstone GED engine and other instruction-level consumers.

Base: `03200ff86af43acbb4ec7f1374e4f49204eab7cb`  
Final local commit: `e7d6d0504cbeeb289a249cf343edb75dff6f1ec0`

Seven ordered Git patches; 57 changed files, 9,677 insertions and three
deletions. These changes do not modify any existing Sandstone source
files. Nothing was pushed.

## Apply (choose one method)

From a clean libstone checkout:

```sh
git am /absolute/path/to/EDIR-Patches/patches/*.patch
```

Or apply the exact aggregate diff without creating commits:

```sh
sh /absolute/path/to/EDIR-Patches/apply.sh
```

The script performs a checked aggregate application. The patches form
an ordered series; apply all before building. Both replay methods were
tested against snapshots of the base blobs/modes and all 57 resultant
files matched exactly.

## Seven patches

1. **Model and validation:** architectural contexts/features, complete wire
   bit ownership, signed and unsigned domains, register banks, constraints,
   instruction availability and explicit ambiguity/priority rules.
2. **Bidirectional codec:** fixed and mixed-width masks, discontiguous
   fields, canonical LEB128, symbolic fixups, decode index, failure
   statuses, original bytes and bounded lookahead, exact re-encoding.
3. **Interchange and composition:** versioned canonical JSON with exact
   u64 values, bounded CRC32C binary transport, profile overlays and
   validated transactional catalog.
4. **Reference ISA profiles:** executable miniature RV64/C, AArch64,
   x86-64, Wasm, eBPF and big-endian PowerPC; 22 explicit wire goldens
   and independent GNU assembler cross-check.
5. **CCINT verification:** bounded exact/exhaustive versus sampled
   verdicts, pairwise overlap certificates, counterexamples and
   verification CLI.
6. **Sandstone adapters:** import actual ArchML and SimpleISA profiles
   and real forward-only DSymspec catalogs without fabricating inverses.
7. **C11 ABI, CLI and integration:** stable opaque SDK, metadata queries,
   installed CMake targets, tools, examples and aggregate Novostone wiring.

## Build and run

From the repository root:

```sh
cmake -S novostone/EDIR -B build/edir -DEDIR_BUILD_TESTS=ON
cmake --build build/edir
ctest --test-dir build/edir --output-on-failure

build/edir/edir check novostone/EDIR/profiles/rv64-mini.edir.json
build/edir/edir encode novostone/EDIR/profiles/rv64-mini.edir.json rv64.add 1 2 3
# b3003100
build/edir/edir decode novostone/EDIR/profiles/rv64-mini.edir.json b3003100
build/edir/edir-verify novostone/EDIR/profiles/rv64-mini.edir.json --form rv64.c.nop
build/edir/adapters/edir-import archml sandstone/archml/stdspec/riscv64.am rv64.edir.json
```

For a lean shared core, set `BUILD_SHARED_LIBS=ON`,
`EDIR_BUILD_ADAPTERS=OFF` and `EDIR_BUILD_VERIFY=OFF` at configure time.
The installed package exports `Novostone::EDIR`, and optional
`Novostone::EDIRVerify` and `Novostone::EDIRAdapters`. For complete format
and policy/API documentation see the new repository directory's README,
docs, profile examples and installed-consumer sample.

## Boundaries

EDIR is an IR and reference codec, **not GED itself**, an assembler, a
linker, emulator or full behavioral instruction-semantics engine.
Complex dynamic x86 memory/prefix encodings and arbitrary forward-only
DSymspec recipes are explicitly external or unavailable when they cannot
be represented reversibly. The adapter coverage counts are admitted
descriptions, not exhaustive architecture conformance. The verifier
returns Unknown for incomplete universal reasoning and does not treat
sampled tests as proof. Exact decoding/re-encoding and canonical
mnemonic encoding are separate contracts. EDIR emits relocation fixups,
not relocated objects or native executable files.
