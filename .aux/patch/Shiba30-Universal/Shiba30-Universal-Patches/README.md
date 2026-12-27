# Shiba30 Universal Frontend Engine

Nine ordered Git patches for Chubek/libstone, based on the commit in BASE.txt.
The patches retain Shiba30 as a frontend-only engine, preserve the existing C23
entry points and C ABI, and introduce language-neutral composition services.

## Apply

From your libstone checkout:

    sh /path/to/Shiba30-Universal-Patches/apply.sh

Alternatively, to create individual commits (on a clean checkout):

    git am /path/to/Shiba30-Universal-Patches/patches/*.patch

The patches are ordered and depend on preceding patches. Apply either way, not both.

## Patch sequence

1. Language-neutral source preparation, lexing and native lifecycle.
2. Profile composition SDK and existing C23 reference profile.
3. Independent Pascal frontend, binding, diagnostics and validated repairs.
4. Independent Scheme frontend, binding, diagnostics and validated repairs.
5. Bounded token-tree macros and Firestone LibLR DFA lexers.
6. Compositional C23 ATX and hygienic PPX AST expansion.
7. Tria, Aurocks and NeoTMG parser providers and ASDL contracts.
8. Verified Firestone frontend IR and MLVM dialect exports.
9. Manifest-driven CLI, scripted semantic and IR services, installation and documentation.

## Build and try

    cmake -S cornerstone/Shiba30 -B build/shiba-universal -DSHIBA30_BUILD_TESTS=ON -DXTL_USE_INTERNAL_UTF8PROC=ON
    cmake --build build/shiba-universal
    ctest --test-dir build/shiba-universal --output-on-failure
    build/shiba-universal/Core/shiba-front --list-profiles

A standalone custom language example demonstrates YAML configuration,
scannerless grammar, CCAMR Lua semantics, typed MLVM dialect lowering and graph export:

    build/shiba-universal/Core/shiba-front --manifest cornerstone/Shiba30/Languages/LanguageX/LanguageX.yaml --target graph cornerstone/Shiba30/Languages/LanguageX/example.txt

See the patched repository documentation for dependencies, SDK contracts, provider
configuration, registration and examples.

## Boundaries

Pascal and Scheme implement documented, independent subsets rather than complete
standard conformance. Generic profiles require language-specific grammar and semantic
rules. MLVM lowering uses the upstream flat typed SSA dialect model; arbitrary
regions and CFG are not claimed. The external parser process is bounded but not an
OS security sandbox. No native code generation is added. Neither these patches nor
the local commits have been pushed.
