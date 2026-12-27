# NeoTMG enhancement and MLVM backend patchset

Base libstone commit: `2f70db72d2be79a596a19e160971cb453784e6e6`.

Seven ordered Git patches implement the assessment's seven development
areas, including the additional dialect-aware MLVM backend request.
All source changes are under `cornerstone/NeoTMG` except the GitHub
Actions workflow. There are no bundled compiler binaries, vendored
dependencies, or changes pushed to GitHub.

## Apply

From a Libstone checkout, use:

    sh /absolute/path/to/NeoTMG-Patchset/apply.sh

The helper finds the Git root, warns if HEAD differs from the base, and
checks the entire series before applying it as uncommitted changes.
Alternatively, from the Git root:

    git apply --check /path/to/NeoTMG-Patchset/patches/*.patch
    git apply /path/to/NeoTMG-Patchset/patches/*.patch

To retain the individual commits on a clean branch:

    git am /path/to/NeoTMG-Patchset/patches/*.patch

Apply all seven in order; some integration tests rely on subsequent
patches and build targets. Do not mix `git am` and `git apply`.

## Series

1. **Extension ABI v2 and MuLL:** fix broken IPC/Open3 transport, bounded
   shared process transport, structured scanner callbacks, all eight
   native plugin roles, lifecycle hooks and backward-compatible ABI v1.
2. **Grammar linker and TMG-IR:** static linking, source spans, warnings,
   recursion/nullability/commitment analysis, executable verified flat
   IR with the historic reference interpreter, memory/scan/output budgets
   and standalone Perl export.
3. **IDL semantics:** strict model validation, per-target checks,
   Protobuf qualification and stable field IDs, accurate entry contracts,
   typed JSON wire values, compatibility comparison. Retains natural VM.
4. **Native SSA:** eager i64 operations including unused trapping
   division, CFG, dominance, ABI parameters, phi/block argument transfers,
   LibDSL selection, independent Firestone LibIR/LibRegAlloc profile.
5. **Typed artifact SDK and MLVM:** pass contracts, versioned artifacts,
   digest provenance, stale model invalidation, CLI integration,
   real MLVM registry and syntax verifier, user-defined dialects and
   checked alias/procedural lowering, wrapping i64 execution, MLVM scalar
   MuLL/graph/Mu3AC/AMD64 assembly and integer native object export.
6. **Firestone grammar diagnostics:** actual LibDiag rendering,
   LibRepair + LibSema arity-aware suggestions with exact source edits
   and explicit uncertainty. Suggestions do not auto-edit.
7. **Build/CI and docs:** POSIX Make targets, strict no-skip check,
   GitHub Actions workflow, usage and SDK documentation.

## Build and exercise

    cd cornerstone/NeoTMG
    make test
    make check

`make test` runs the core and any built optional integrations.
`make check` builds native XS, LibDSL codegen, MuLL, CCAMR, MLVM,
Firestone diagnostics and the Firestone native profile, then fails on
missing/skipped required tests. Requires POSIX/Linux, Perl with XS
development headers, a C/C++20 toolchain, Lua, Tcl or Xtl, and protoc.
The optional paths refer to the current Libstone checkout, not a separate
dependency bundle.

Try a compiled grammar:

    bin/neotmg grammar-check examples/postfix.t
    bin/neotmg grammar-ir examples/postfix.t

Try the custom MLVM dialect, whose operations are truly registered
and verified in MLVM:

    printf 6x7 | bin/neotmg translate examples/dialects/calc.t --full \
        --dialect examples/dialects/calc.json \
        --pass mlvm --pass mlvm-run
    # 42

Try executing a standard integer SSA artifact through MLVM:

    printf '2+3*4\n' | bin/neotmg translate examples/postfix.t \
        --plugin examples/extensions/Tools.pl --pass postfix-ir \
        --pass mlvm --pass mlvm-run
    # 14

Try native integer object export, preserving eager i64 semantics:

    printf '2+3*4\n' | bin/neotmg translate examples/postfix.t \
        --plugin examples/extensions/Tools.pl --pass postfix-ir \
        --pass mlvm --pass mlvm-ssa-export --pass native -o expression.o

Consult the patch-added SDK/mlvm.md for dialect declarations, script
authoring, registry reflection, procedural lowering and MLVM's native
floating-point/Boolean pipeline.

## Scope and limits

This series implements concrete, tested functionality rather than
claiming complete standards conformance. The MLVM surface available at
the base commit is flat SSA, so arbitrary native CFGs, region bodies,
parameters, calls or memory are intentionally rejected by the flat
MLVM adapter. The separate integer CFG native backend handles parameters
and control flow. MLVM supports native finite binary64/Boolean compilation;
the integer path has explicitly wrapping or trapping semantics.
Custom registered operation signatures do not by themselves define
execution: a verified lowering is required. Alias authors and procedural
passes are trusted to preserve semantic meaning.

IDL wire validation is a typed JSON-compatible boundary, not a complete
binary marshaller or every target IDL standard. Native code generation is
single-function Linux SysV AMD64, not a whole-program optimizer or a
complete ABI for arbitrary aggregates/pointers/floating-point arguments.
Resource budgets are not a security sandbox. Plugins, regexes, BigInt
computation and external tools still require trusted input and suitably
controlled execution.

The assessment's recommended direct Libstone integrations are in place
where implemented: native LibDSL/LibIR/LibRegAlloc, MLVM's Tria parser
and dialect registry, its integer interpreter and MuLL backend, native
CCAMR, and LibDiag/LibRepair/LibSema diagnostics. Further optional
adapters to ASDL, LibFront/LibLR, other Firestone backend interfaces,
ObjChain and Weighstone are future extension opportunities; the
reference TMG semantics and current MLVM contracts were not replaced
with speculative adapters.

See VERIFICATION.md and the full check log for tested configurations.
