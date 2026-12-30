# ProofGen completion matrix

The starting checkout was `6721273f5c8b234d9201a9895c95c779e6b5e196`.
Its 24 ProofGen commits run from `73e562659` through `6721273f5`, after
`4f6f10cba6d6aae005b1b499e7f63f18fcc3680d`. The 24 patches in the prior
archive have the same ordered stable patch IDs. Replaying that archive on
its own recorded base, `c92e37cf2fde703b3b3d30b56e9ffaa7457fb407`, produced
its recorded tree `f42499c5b292855cf01e7b70c8cbc33c255d9e13`. The completion
series starts at the actual checkout, including the two intervening non-ProofGen
commits.

`VERIFIED` applies to the specific statement checked by a kernel or an
independently checked certificate. `IMPLEMENTED` describes executable support;
passing regression or differential tests does not establish a theorem.

| Area | Status | Checked scope and remaining boundary |
|---|---|---|
| Constructive admission | IMPLEMENTED | FSD1/FHI1 replay precedes extraction. Exact source bytes or the expected inductive signature can be pinned. FSD1 and FHI1 are separate from HOL; using a self-contained FHI1 signature does not establish an application’s expected theory identity. |
| Source-to-runtime correspondence | PARTIAL | The C++ extractor recomputes relevance and lowering. Uniform dependent eliminators and transport that reduces to `Refl` are supported; nonuniform motives and neutral computational `J` are rejected. There is no general erasure theorem. `apply_constructive[_for]` kernel-checks exact closed source arguments, including erased ones, and issues a certificate for that application. Raw HPIR evaluation still checks runtime shape only. |
| Inductive data | PARTIAL | Indexed data may lower to a uniform runtime representation. Some local mutual or composite data disappear by kernel normalization. Grouped folds support open mutual families, positive nested products and function codomains, including Nat-index dependencies. Non-regular parameter-changing and universe-polymorphic families remain unsupported. |
| Higher-order computation and termination | PARTIAL | Closures, natural recursion and structural folds have typed IR operations. The FHI1 accessibility SDK admits source recursors over arbitrary FSD1-definable Nat relations with checked predecessor evidence. Open named recursion without a witness and neutral computational J remain rejected. |
| Synthesis | PARTIAL | Supported HOL, SyGuS and inductive specifications are checked against the exact candidate. Checked bounded exhaustion is available separately from executable outcomes. Grammar search supports cost and checked refutations; unknown or resource-limited search is inconclusive. Executable HOL lowering is limited to Bool, Nat, Int and BV64. A valid but unlowerable best candidate can stop ProofGen without an executable witness. Recursive inductive candidates require an existing checked structural eliminator; there is no compiler for general well-founded candidates. No direct LibSynth/Weighstone proposal adapter is linked into ProofGen. |
| Local compiler transformations | IMPLEMENTED | Witness replay reconstructs the changed subterm and checks ordered intermediate programs. The local rewrite semantics are trusted C++ code. Equivalence is pure denotation with total inputs; it does not imply preservation of fuel, traps, allocations or runtime cost. |
| FHI1 compiler example | VERIFIED | Kernel-checked preservation for unary increment trees, including a separate law quantified over every initial natural accumulator. It is not a theorem about new source operations, the extractor or the emitted code. |
| CFG/SSA and effects | PARTIAL | `HPSSA1` independently checks scalar instructions, definitions, branches, typed joins and complete graph coverage, and composes with the rewrite checker. The model uses private immutable registers. The separate HPMEM1 ordered effect calculus and native AMD64 decoder validate static-offset word loads/stores, aliasing, full final memory and ordered effects. Dynamic addresses, loops, external effects and general low-level preservation remain outside this and HPSSA1 profiles. MLVM is a separate scalar profile. |
| OCaml, Standard ML, Scheme, Haskell | PARTIAL | The source emitters enforce strict left-to-right IR operand order and explicit branch selection. Tests independently execute generated programs on Zarith-backed OCaml, Poly/ML, Guile and GHC. Per-artifact replay is canonical-source equality. There is no independent semantic checker for these languages, and the external ABI requires well-formed pure, total inputs. |
| C11, C++17, Python, Rust | PARTIAL | Python and C++ have exact arithmetic in supported profiles; `python-bv64` independently decodes actual masked Python source and replays exact HOL equality; C and Rust use explicit checked bounded scalar/product interfaces and can report overflow or exhaustion. Canonical-source replay checks artifact identity, not independent language semantics. |
| Fixed-width C/C++ and AMD64 | VERIFIED | The separate checked-source and checked-machine profiles independently decode supported pure BV64 expressions and replay exact unconditional HOL equality. The source proof assumes the downstream compiler; the machine proof assumes the declared ABI and unobserved permitted clobbers. A separate checked native memory profile covers static aligned accesses to a declared region. Arbitrary pointers, arbitrary control flow or foreign calls remain unsupported. |
| MLVM | PARTIAL | Replay decodes actual word-profile JSON as scalar SSA, checks its reconstructed BV64 term, and optionally invokes linked ILKERN structural verification. The equality is against the word lowering and modeled opcodes, not against arbitrary ILKERN execution. |
| SDK, CLI and declarative profiles | IMPLEMENTED | Installed SDK exposes independently replayable pipelines and stage proposals. Typed declarative profiles parse back to the exact program. Registered ChickenML, CCAMR and Xtl provers can propose certificates through `extension_verifier`. Replay does not invoke them; policy and proof authority remain with LibProof. Native callbacks and Xtl scripts require a trusted host. |
| DSLGen, CCLog, Shiba30, ASDL and NeoTMG | PARTIAL | The language command lowers replayed constructor definitions and publishes the actual DSLGen/CCLog products. The companion tools consume the products; NeoTMG consumes DSLGen-canonicalized tokens. Arbitrary grammars and cross-family fields are outside this fold profile, and there is no general frontend-to-fold correspondence proof. |
| Amalgam8 and Tourchstone | PARTIAL | `c-bv64-interop` proves the checked C word computation. The C wrapper is compiled and executed. The XBind ABI probe is compiled and its generated Rust crate calls the compiled C artifact in execution tests. Wrapper semantics and foreign linkage in general are outside the proof. |

For the master-branch follow-up, see [ADVANCED.md](ADVANCED.md) for the new profiles and limitations. The historical verification table below describes the earlier revision, not a fresh full-toolchain build.

## Trust boundaries

- **Kernel admission:** LibProof HOL/DTT and Henpeck’s FHI1 checker check
  their respective rules, contexts, theories and evidence. Axiom policy is
  explicit; replay does not reinstate privileged status from serialized bytes.
- **Program admission:** ProofGen’s verifier, binder checks, evaluator and
  lowerers are trusted implementations of their documented fragments. The
  checker does not admit a theorem from a solver status, a sample run,
  a target callback or a stage’s proposed replacement.
- **Target admission:** `parsed-model`, `checked-source` and
  `checked-machine` have different statements and assumptions.
  `canonical-source` is byte reproducibility; `host-validator` depends on the
  embedding application. None of these labels authenticates the origin of a
  bundle.

### Erasure rules

The representation checker derives source types with the original kernel
in the original telescope. The following are the only omission rules:

| Omission | Admission condition |
|---|---|
| An entire result | Its normalized type is a universe or identity, a Pi with erased codomain, or a Sigma with both components erased. Its IR value is unit. |
| A lambda binder, application argument or let binding | Its checked domain or annotation has an erased representation. The binding is still tracked in the source telescope. A computational lookup of an erased variable is rejected. |
| A Sigma component or an ordinary constructor field | Its checked representation is erased. Projections and patterns follow the same layout as construction. |
| FHI1 family indices | The family has a supported uniform runtime layout. Indices still constrain legal source arguments; the motive must have the same runtime representation under fresh indices and scrutinee. |
| Computational transport | The kernel must reduce it, including transport specialized by a checked closed application. A neutral computational `J` is rejected. |

These are checks implemented by the extractor, with differential tests against
kernel normalization. The trace records the admissions used by extraction;
it is reproduced by replay and is not an independent erasure proof.

## Reproduce the checks

Use the real functional toolchains (OCaml with Zarith, Poly/ML, Guile and
GHC), Python, C/C++, Rust 2024, Tree-sitter and Perl. Set `MLVM_DIR` and
`Quoinstone_DIR` to the respective installed CMake package directories.
The interop test also requires `shiba-front`, `asdlc`, `neotmg`, `amalgam8`
and `xbind`. They can be on `PATH` or passed as CMake cache paths.

```sh
cmake -S cornerstone/Henpeck -B build/proofgen-audit \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DHENPECK_EXTENSIONS_CCAMR=ON -DHENPECK_EXTENSIONS_XTL=ON \
  -DHENPECK_PROOFGEN_REQUIRE_TOOLS=ON -DHENPECK_PROOFGEN_INTEROP_TEST=ON \
  -DHENPECK_PROOFGEN_WITH_MLVM=ON -DMLVM_DIR="$MLVM_DIR" \
  -DHENPECK_QUOINTEX_TEST=ON -DQuoinstone_DIR="$Quoinstone_DIR"
cmake --build build/proofgen-audit --parallel 2
ctest --test-dir build/proofgen-audit --parallel 2 --output-on-failure

cmake -S firestone/libproof -B build/libproof-audit \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DFIRESTONE_BUILD_PROOF_WEIGHSTONE_TESTS=ON
cmake --build build/libproof-audit --parallel 2
ctest --test-dir build/libproof-audit --output-on-failure
python3 -B -m unittest discover -s cornerstone/Henpeck/tests
```

For the sanitizer builds use separate build directories with
`-DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all"`
and the same value for `CMAKE_CXX_FLAGS`. The prebuilt companion tools and
MLVM/Quoinstone dependencies are separate from the instrumented Henpeck
and LibProof targets. The native execution tests retain ABI execution and
disable only Clang's C++ function-metadata check at the raw-code call
instruction: the emitted AMD64 bytes do not carry that compiler metadata.

## Results on Linux x86-64

| Configuration | Passed |
|---|---:|
| Strict Clang 23.1.5 Debug; CCAMR, Xtl, QuoinTeX, linked ILKERN and companion-tool tests enabled | 82 / 82 Henpeck CTests |
| Same Henpeck configuration under ASan and UBSan | 82 / 82 Henpeck CTests |
| Strict LibProof, including optional Weighstone test | 14 / 14 CTests |
| LibProof under ASan and UBSan, including optional Weighstone test | 14 / 14 CTests |
| C++17 ProofGen SDK with Simdette disabled, including install and relocation | 2 / 2 focused CTests |
| Henpeck miniature kernel | 14 / 14 tests |

The constructive suite ran 510 checks and the verified compilation suite
ran 5,622, including tampered certificates. Each of the four functional
toolchains matched 145 differential results and 10 evaluation-order probes.
The checked C11 and C++17 source programs each matched 4,096 independent
executions. The C11 and Rust imperative profiles each checked 996 signed
arithmetic cases. The native profile ran 4,608 generated AMD64 calls in its
differential test. The interop test also ran 1,024 calls through the generated
Rust binding linked to the checked C program.
