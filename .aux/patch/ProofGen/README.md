# Henpeck ProofGen — 24 Git patches

Base: c92e37cf2fde703b3b3d30b56e9ffaa7457fb407
Result tree: f42499c5b292855cf01e7b70c8cbc33c255d9e13

56 files changed, 5,941 insertions, 8 deletions. The archive is an ordered
Git format-patch series; apply **all** patches in numeric order. Some
intermediate commits refer to interfaces introduced later in the series.
No changes have been pushed upstream.

From a clean libstone clone at the stated base:

```sh
unzip /path/to/ProofGen-Patches.zip -d /tmp/ProofGen-Patches
cd /path/to/libstone
git switch -c henpeck-proofgen c92e37cf2fde703b3b3d30b56e9ffaa7457fb407
(cd /tmp/ProofGen-Patches && sha256sum -c SHA256SUMS)
git am --whitespace=error /tmp/ProofGen-Patches/*.patch
git rev-parse HEAD^{tree}
```

The resulting tree should match RESULT_TREE. The applied commit hashes can
differ because Git records the local committer metadata.

## Components and pipelines

- Patches 01–06: typed computational IR, serialization, evaluator and
  constructive extraction from original checked FSD1/FHI1 proofs.
- Patches 07–09: HOL/SyGuS synthesis, inductive synthesis, checked HOL
  definitional equations and proof replay.
- Patches 10–13: typed rewrite engine, verified pass DAG, portable
  certificate and a compiler with a true universal FHI1 preservation proof.
- Patches 14–19: 13 target registrations, real source backends
  (OCaml, SML, Scheme, Haskell, Python, C, C++, Rust), MLVM ILKERN,
  checked AMD64 machine code, checked C/C++ BV64 source, and declarative
  target profiles plus public registry.
- Patches 20–24: composed pipelines, public stage/target SDK, CLI,
  installation, regression tests and documentation.

The full interface is documented in
`cornerstone/Henpeck/Extraction/ProofGen/README.md`. Build the series:

```sh
cmake -S cornerstone/Henpeck -B build/proofgen \
  -DHENPECK_WITH_SIMDETTE=OFF \
  -DHENPECK_EXTENSIONS_CCAMR=OFF \
  -DHENPECK_EXTENSIONS_XTL=OFF \
  -DHENPECK_PROOFGEN_REQUIRE_TOOLS=ON \
  -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build/proofgen --parallel 2 --target henpeck henpeck-proofgen \
  hp_proofgen_ir hp_proofgen_constructive hp_proofgen_synthesis \
  hp_proofgen_inductive_synthesis hp_proofgen_hol_equations hp_proofgen_verified \
  hp_proofgen_functional hp_proofgen_imperative hp_proofgen_target_sdk \
  hp_proofgen_pipeline hp_proofgen_mlvm hp_proofgen_sdk hp_proofgen_checked_word
ctest --test-dir build/proofgen -R '^henpeck\.proofgen\.' --output-on-failure
build/proofgen/henpeck-proofgen targets
```

Use OCaml with Zarith, Poly/ML, Guile, GHC, Python 3, a C11/C++17 compiler,
and rustc to execute the generated source tests.

## Assurance and bounds

All three pipelines have executable implementations, tests and independently
replayed evidence, for their explicit supported domains. This is not a
claim that the entire compiler, all language/runtime implementations, or
the IR rewriter's metatheory have been mathematically verified. The example
compiler has a kernel-checked universal preservation theorem. Checked
source and machine profiles are restricted to pure fixed-width expressions;
other emitted source is canonical replay plus external toolchain testing.
General dependent erasure, arbitrary classical witness extraction, general
recursion, unbounded search, and arbitrary-target semantic correspondence
are not silently asserted. See the in-tree documentation for details.
