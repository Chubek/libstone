# ProofGen: proof-directed program generation

ProofGen is a C++17 library and command-line tool. It separates three
pipelines that share a typed, pure computational IR, independently replayable
transformation witnesses, and a pluggable target registry.

See the [completion matrix](COMPLETION.md) for the audited scope, evidence,
and open proof obligations.

| Pipeline | Input | Evidence | Output |
|---|---|---|---|
| Constructive extraction | Checked FSD1/FHI1 term | Original certificate and deterministic relevance-aware lowering | HPIR1 |
| Proof-directed synthesis | Typed SyGuS problem, HOL equation, HOL or inductive synthesis plan | Exact original specification and independently replayed witness/certificate | HPIR1 |
| Verified compilation | Typed HPIR1, or an extracted compiler and its preservation proof | Typed local rewrite witnesses, ordered pass DAG, and (where supplied) FHI1 theorem | Optimized HPIR1 and target artifact |

An existence theorem in classical HOL is not an executable witness. Extraction
uses constructive computational terms; synthesis admits a proposed implementation
only after proving its exact specification. An exhausted bounded search is
Unknown, not a proof of nonexistence unless the underlying decision procedure
actually supplies such evidence. Unconditional HOL function equations can be
lowered after replay, but arbitrary classical existence, axioms or assumptions
cannot authorize a program.

## Build and use

```sh
cmake -S cornerstone/Henpeck -B build/henpeck
cmake --build build/henpeck --target henpeck henpeck-proofgen
h=build/henpeck/henpeck-proofgen
"$h" targets
"$h" extract my-function.fsd --target ocaml --out extracted
"$h" synth specification.sl --height 4 --target python --out synthesized
"$h" hol theory.fst definition.fsp Qualified.function --target cpp --out implementation
"$h" language calculator.hen --target python --out language
"$h" compile program.hpir --target x86-64 --out compiled
"$h" compiler-demo --target python --out compiler
"$h" replay compiler/proofgen.hppg --artifacts compiler/target
"$h" run compiler/proofgen.hppg -- 'PGSucc(PGZero())'
```

See `--help` for current syntax, and the typed argument grammar in
`Arguments.hpp`. The two executable names are interchangeable:
`henpeck proofgen ...` is also supported. A new output directory is required.
Bundles include the exact original input, intermediate and optimized IR, pass
certificate, target manifest, generated artifacts and the assurance contract.
Replay checks the certificate and target; when the target directory is present
beside the bundle it also checks the actual file bytes. Pass `--source` to
pin the expected source or `--target` to pin the expected target. These
certificates are not authenticity signatures. `run` interprets the checked IR,
not arbitrary emitted machine code; `--entry` selects another function in the
bundle.

## Embedding

Link the exported CMake target `Henpeck::proofgen` and include
`Plugins/ProofGen/Plugin.hpp`. The public SDK supports constructive extraction,
general and inductive synthesis, checked HOL equations, standalone compilation,
serialization, replay, configurable limits, custom targets and custom compilation
stages. All accepted stage proposals are independently checked using the
predefined semantic rewrite rules; an extension cannot add a proof rule simply
by declaring its own transformation valid. See `Stages.hpp` and
`Tests/proofgen/sdk.cpp` for a working custom-stage and target example.

```cpp
#include "Plugins/ProofGen/Plugin.hpp"
using namespace Henpeck::proofgen;
ProofGen engine;
// checked is the serialized original FSD1 or FHI1 proof:
auto output = engine.extract(checked, "ocaml");
auto wire = serialize_constructive_pipeline(output);
auto replayed = load_constructive_pipeline(wire, checked, engine.targets());
```

For dependent domains, use `apply_constructive` (or `apply_constructive_for`
with a pinned FHI1 signature) to apply a certificate to closed source terms.
It checks each exact argument, including erased inputs, against the instantiated
source type. The resulting evidence certifies the closed application or
specialization. Running a generated entry point or `proofgen run` with ordinary
HPIR values checks the runtime domain and does not check erased source indices.

For HOL and SyGuS, `synthesize_general_with_strategy` accepts proposal tactics.
`extension_verifier` adapts a registered ChickenML, CCAMR or Xtl prover to
that interface. Replay checks the exact candidate without running its
extension. `replay_bounded_exhaustion` checks the separate bounded refutation
evidence; exhaustion cannot authorize executable output.

A pass plan can specify a parent ordinal for each stage instead of always
appending to a linear sequence. All nodes, including discarded branches, are
checked; the last stage is the selected output. The SDK also accepts host stages
that propose a rewrite. These plugins and target callbacks are trusted
in-process code; use process isolation for untrusted native extensions.

## Target selection and custom languages

| Target IDs | Contract |
|---|---|
| ocaml, sml, scheme, haskell | Exact arithmetic, higher-order terms and supported structurally recursive data; OCaml uses Zarith |
| python, cpp | Exact arithmetic and supported higher-order/data forms (C++ uses Firestone BigInt) |
| c, rust | Checked bounded Nat64/Int64 profile, BV64 modular arithmetic, supported scalar and product functions |
| c-bv64, cpp-bv64 | Independently parsed, checked unsigned fixed-width straight-line source |
| c-bv64-interop | Checked C11 word program plus replayed C header, Amalgam8 wrapper source and Tourchstone XBind spec |
| mlvm | Independently decoded word-profile ILKERN SSA against the lowered BV64 term, optional linked structural verifier |
| x86-64 | Independently decoded and proof-checked SysV AMD64 machine bytes for a bounded pure BV64 profile |
| prefix | Declarative typed token/delimiter profile and independent parse-back |

To define a declarative language profile:

```sh
henpeck-proofgen profile-default > profile.txt
# Edit the profile's distinct tokens and delimiters.
henpeck-proofgen targets --profile profile.txt
henpeck-proofgen extract my-function.fsd --profile profile.txt --target prefix --out generated
```

The declarative profile is a reversible, typed presentation of the computational
IR, not a parser generator for arbitrary existing source grammars. Implement
other targets by registering a renderer and validation callback in
`TargetRegistry`, declaring the exact assurance contract. Host validation does
not confer kernel proof authority. See `Targets/Functional.md`,
`Targets/IMPERATIVE.md`, `Targets/MLVM.md` and `VERIFIED.md` for emitted
interfaces and execution examples.

## Advanced profiles

See [ADVANCED.md](ADVANCED.md) for positive nested and mutual folds, source
accessibility recursion, the `python-bv64` checked target, and independent
native memory effect replay (`memory-native` / `memory-replay`). Memory effects
use the separate HPMEM1 calculus rather than pure HPIR transformations.

## Assurance boundary

The checker accepts pure typed terms, acyclic named calls, structural
recursion over regular positive nested and mutual inductive families, higher-order closures on supported targets,
and explicit arithmetic. FHI1 source proofs are replayed in the exact original
signature; erased indices and proofs still constrain source-typed inputs.
Nonuniform dependent computational motives, neutral computational J and unrestricted named recursion remain rejected. The accessibility recursor admits arbitrary FSD1-definable well-founded relations on Nat-coded states with kernel-checked evidence. Local uses of otherwise unsupported representations can be
specialized by definitional reduction in the original kernel before lowering.
Each target has explicit additional restrictions. The C/Rust checked bounded arithmetic ABI is not mathematical
unbounded arithmetic. Neither target resource consumption nor compiler timing is
proved by a pure denotational equivalence certificate.

The FHI1 example in `VerifiedExample.hpp` is a compiler implemented and proved
inside the proof kernel, with a universal semantics-preservation theorem, then
extracted to the shared IR. The general IR transformation checker reconstructs
each accepted rewrite; its metatheory and the C++ implementation are trusted,
not themselves mechanized. The checked word backends validate actual emitted
source or machine bytes against exact HOL expressions. Ordinary canonical-source
backends regenerate and compare emitted bytes, and are tested with real external
compilers/interpreters. They do not prove the downstream compiler or runtime.
MLVM structural validation is not a general proof of MLVM semantic preservation.
ProofGen is a foundation for CompCert-style developments, not a mechanically
verified implementation of an entire production compiler.

`language` lowers checked HOL constructor definitions to structural folds in
the supported scalar-denotation profile and bundles the DSLGen and CCLog
frontend products under `frontend/`. Replay checks their bytes if that
directory is present, or explicitly selected with `--frontend`. Shiba30,
ASDL and NeoTMG consume those products in the interop tests. Their general
correspondence with the executable fold is not proved.

Changed canonical source emitters can reject older bundles whose target bytes
no longer match. Regenerate those bundles from the pinned input. A successful
target proof applies only to the artifact and assumptions it checks.

## Tests

```sh
ctest --test-dir build/henpeck -R '^henpeck\.proofgen\.' --output-on-failure
```

Enable `HENPECK_PROOFGEN_REQUIRE_TOOLS=ON` to require Python and all four
functional execution toolchains. Provide `rustc`, `cc` and `c++` on `PATH`
to exercise all of the imperative targets.
Enable `HENPECK_PROOFGEN_WITH_MLVM=ON` and provide an installed MLVM CMake
package to use the actual ILKERN structural checker.
Enable `HENPECK_PROOFGEN_INTEROP_TEST=ON` for the Shiba30, ASDL, NeoTMG,
Amalgam8 and XBind test, which also links a Rust 2024 consumer.
Those executable paths can be set explicitly through the corresponding
`HENPECK_PROOFGEN_*` CMake variables.
