# Shiba30 extensible frontend services — patch series

Base: Chubek/libstone master commit
`48804db66e80ecd0348db6cbc50268113c03dad8`.

These patches implement the frontend-only design. They neither introduce native
code generation nor change another Libstone subsystem. Existing parsing,
preprocessing, AST/CST and serialization functionality is retained. The shipped
C23 semantic model is opt-in as before, and the same provider result is now
available through native and SDK queries.

## Apply

Unzip this archive outside the checkout. From the Libstone repository root:

```sh
sh /path/to/Shiba30-Frontend-Patches/apply.sh --check
sh /path/to/Shiba30-Frontend-Patches/apply.sh
```

Or:

```sh
git apply --check /path/to/Shiba30-Frontend-Patches/0*.patch
git apply /path/to/Shiba30-Frontend-Patches/0*.patch
```

The series is ordered and has shared interfaces/build dependencies. Apply **all
eight patches** before building; the individual patches concern distinct
subsystems, not standalone buildable releases. Check applicability first if
your checkout has moved past the base. No commit or push is performed.

| Patch | Purpose |
| --- | --- |
| 01 | Native/SDK semantic provider registry, replaceable default services, additive rules, model snapshots, revision invalidation, pipeline reanalysis |
| 02 | C23 default type/binding/control/constant/flow checking using Firestone/Weighstone/Wetstone |
| 03 | LibDiag source-aware structured diagnostics, info/labels, locale catalog, policy, suggestions and fixes |
| 04 | LibRepair candidate generation, preview, scope-aware typo/rule search, extension provider and validator registration |
| 05 | CCAMR Lua analysis diagnostics and semantic/diagnostic queries; read-only Xtl commands |
| 06 | Optional Firestone LibFront AST contract/constraint and LibType bridge |
| 07 | Optional LibRepair/LibSynth example-directed and LibProof certificate adapters |
| 08 | CMake/install/test integration and frontend SDK documentation |

Build and run tests:

```sh
cmake -S cornerstone/Shiba30 -B build/shiba30 -DSHIBA30_BUILD_TESTS=ON
cmake --build build/shiba30 -j4
ctest --test-dir build/shiba30 --output-on-failure
```

See `cornerstone/Shiba30/FRONTEND-SERVICES.md` and the accompanying subsystem
manuals after applying. Optional C++ bridge headers require Firestone's SDK
include directory, and the optional advanced repair header also requires Boost.

## Scope of verification

`VERIFICATION.md` describes what was tested and remaining limitations.
Semantic status CHECKED means the installed checks finished, not complete
ISO C23 conformance. The built-in checker is conservative and retains an
INCOMPLETE state for unresolved obligations. Physical source edits are only
offered when provenance is unambiguous. A candidate accepted by the fresh
frontend validator is not thereby proved behaviorally correct. No files are
modified automatically by a repair search.
