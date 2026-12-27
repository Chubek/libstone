# GED 0.1.0 patch series — Libstone

Twelve new Git patches implement `sandstone/ged` as a profile-driven
runtime over Novostone EDIR 0.2. They change 33 paths (1,965 insertions,
4 deletions). This archive also carries the eight previously delivered
EDIR 0.2 prerequisite patches in a separate directory, so an unchanged
checkout of master at the recorded base can apply the entire stack.

## Application

Unzip, then from the Libstone repository root:

```sh
# ONLY if the previously delivered EDIR 0.2 series is not already applied:
git am /path/to/GED-Patches/prerequisite-EDIR-0.2/*.patch
# Apply the new GED series:
git am /path/to/GED-Patches/patches/*.patch
```

If EDIR 0.2 is already present, skip its entire prerequisite directory.
If some EDIR commits were applied independently (especially the gitlink
mapping repair), inspect the current changes and apply only the missing
prerequisites. Do not reapply patches already present.

Alternatively, on a tree with EDIR 0.2 already present:

```sh
git apply --check /path/to/GED-Patches/GED-combined.diff
git apply /path/to/GED-Patches/GED-combined.diff
```

Do not use both the combined diff and the individual GED patches. Git am
replay was verified from the original master base through all eight
prerequisites and all twelve GED patches; the final tree hash matched.

## New patches in order

1. Immutable profile registry and compiled context sessions, bounded cache,
   checked providers, encode/decode, stream and relocation facade.
2. Versioned opaque C11 embedding ABI and typed C++20 public SDK.
3. Installable CMake SDK, literal ArchML / SimpleISA profile adapters.
4. CLI and core, C ABI, streaming and profile tests.
5. C catalog reflection, transactional encoder handles and statistics.
6. SandAS source directive, injected SandSLAB binary encoder,
   verified ObjChain section handoff.
7. Native consumer integration and all-profile import regressions.
8. Optional exact-byte native lookup table and compiled source-form index.
9. C import API, source notes/variants, external DSymspec catalog SDK.
10. Differential, provider lifecycle, CLI and relocated consumer examples.
11. Public SDK manual, build instructions and Libstone manifest.
12. Dedicated CI configuration and concrete form identity enforcement.

## Build

```sh
cmake -S sandstone/ged -B build-ged -DGED_BUILD_TESTS=ON
cmake --build build-ged -j
ctest --test-dir build-ged --output-on-failure
cmake --install build-ged --prefix "$HOME/.local"
```

See the installed `sandstone/ged/README.md` and `SDK.md` for the
consumer integration build and full ownership/extension contracts.
Copies are included here as `GED-README.md` and `GED-SDK.md`.

GED is a runtime, not a second assembler, object linker, simulator or
compiler IR. Existing EDIR admission determines actual ISA coverage.
Native providers are explicitly trusted, registered and selected.
No changes were pushed to GitHub.
