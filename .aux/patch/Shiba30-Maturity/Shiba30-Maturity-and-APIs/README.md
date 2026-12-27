# Shiba30 — maturity and extended frontend APIs

This archive contains ten ordered Git patches for Chubek/libstone at base
`03200ff86af43acbb4ec7f1374e4f49204eab7cb`, corresponding to the seven
assessment priorities and the three additional requested APIs. The combined
result changes 104 files (9,344 insertions, 276 deletions).

## Apply

From a clean libstone checkout at the base commit, choose **one** method.

    git am /absolute/path/to/Shiba30-Maturity-and-APIs/patches/*.patch

This creates one commit per patch, in order. Or apply the exact aggregate
diff without commits:

    sh /absolute/path/to/Shiba30-Maturity-and-APIs/apply.sh

The script checks the aggregate diff before applying it. The series is
ordered and shares integration points across patches; apply all before
building. Both methods were replayed against snapshots of the base blobs
and modes, and all 104 resulting files matched the tested working tree.
Nothing was pushed.

## Patch map

| # | Scope |
|---|---|
| 1 | Independent ShibaCore, optional native C23, CCAMR, Xtl, native plugin and external-parser capabilities |
| 2 | C23 semantic correctness and extensible Firestone/Weighstone semantic database; target ABI alignments |
| 3 | Tria grammar imports, explicit overrides and conflict detection, lossless CST and semantic binding-identity hygiene |
| 4 | Persistent project snapshots, source and AST identities, dependency-aware queries, cancellation, parallel and independent-partition incremental processing |
| 5 | Structured diagnostic and repair products, LSP UTF-16 ranges, versioned workspace edits, evidence and guarded multi-file validation |
| 6 | Frontend HIR/CFG/SSA and MLVM structural/semantic admission, provenance, effect records and checked IR policy |
| 7 | Versioned capability/trust policy, resource ceilings, manifest/JSON hardening, deterministic fuzz smoke and CI |
| 8 | ASDL std.typed_ast plugin, language-defined type model, checked transformations, Shiba30 adapter and TypedExpr example |
| 9 | First-class native and scripted Pipeline stages, interleaving, profile plans, relinquishment, CLI and cross-patch integration |
| 10 | Tourchstone interoperability, actual dynload/dyninvoke, native services/stages, XBind/DynIDL descriptions and tests |

## Build

On Linux, use CMake 3.20+, a C/C++20 toolchain, pkg-config, libyaml and
the bundled dependencies described by the repository. For the typed ASDL
integration regression, build the actual native ASDL tool:

    cmake -S cornerstone/ASDL -B build/asdl
    cmake --build build/asdl --target asdl-run

Then configure the frontend and all tests:

    cmake -S cornerstone/Shiba30 -B build/shiba \
      -DSHIBA30_BUILD_TESTS=ON \
      -DXTL_USE_INTERNAL_UTF8PROC=ON \
      -DSHIBA30_ASDL_RUN="$PWD/build/asdl/asdl-run"
    cmake --build build/shiba
    ctest --test-dir build/shiba --output-on-failure

Useful entry points:

    build/shiba/Core/shiba-front --capabilities
    build/shiba/Core/shiba-front --list-profiles
    build/shiba/Core/shiba-front --profile c23 --require-checked --diagnostics json input.c
    build/shiba/Core/shiba-front --profile c23 --relinquish-after parse --trace-pipeline input.c
    build/shiba/Core/shiba-front --manifest cornerstone/Shiba30/Languages/LanguageX/LanguageX.yaml --target graph cornerstone/Shiba30/Languages/LanguageX/example.txt

A reduced build disables all optional providers while preserving independent
Pascal/Scheme and in-process Tria:

    cmake -S cornerstone/Shiba30 -B build/shiba-core \
      -DSHIBA30_BUILD_TESTS=ON \
      -DSHIBA30_ENABLE_C23=OFF -DSHIBA30_ENABLE_LUA=OFF \
      -DSHIBA30_ENABLE_TCL=OFF -DSHIBA30_ENABLE_NATIVE_PLUGINS=OFF \
      -DSHIBA30_ENABLE_EXTERNAL_PARSERS=OFF
    cmake --build build/shiba-core
    ctest --test-dir build/shiba-core --output-on-failure

## SDK documentation and examples

After applying, inspect these repository paths:

- cornerstone/Shiba30/Core/ADVANCED-PROFILES.md and Core/PIPELINE.md
- cornerstone/Shiba30/CORE-FEATURES.md and PROVIDER-POLICY.md
- cornerstone/Shiba30/Semantic/README.md
- cornerstone/Shiba30/Core/PROJECT-SDK.md and Core/DIAGNOSTIC-PRODUCTS.md
- cornerstone/Shiba30/Adapters/ASDL/README.md and Languages/TypedExpr/
- cornerstone/Shiba30/Interop/README.md
- cornerstone/ASDL/examples/TypedAST/

## Scope boundaries

Shiba30 is strictly frontend-only. C23 is improved, not exhaustively
conformant; independent Pascal and Scheme remain documented subsets.
Language-specific models provide semantic rules; the framework does not
infer arbitrary languages' semantics. Incremental partitions are usable
via the SDK, but existing language parsers still reparse whole affected
files. The LSP output is diagnostic/code-action data, not a complete
JSON-RPC language server. MLVM remains flat SSA upstream; richer CFG/SSA
contracts are provided independently using Firestone. Verified structure
does not prove transformation equivalence. Typed ASDL checking and
rewrites enforce declared rule contracts, not all language properties.
External processes/native modules are trusted and policy-limited, not
security-sandboxed. Actual foreign scalar execution was verified on
Linux SysV AMD64; the Rust fixture is included but rustc was unavailable.
