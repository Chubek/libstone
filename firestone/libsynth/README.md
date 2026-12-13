# Firestone LibSynth

LibSynth provides independent C++20 headers for bounded program synthesis
over a caller-defined language. An optional adapter connects to Headstone SMTLIB2.

## Generate a NAND expression

Build from the repository root and request XOR.

```sh
g++ -std=c++20 -Ifirestone/libsynth firestone/libsynth/examples/nand.cpp -o /tmp/libstone-nand
/tmp/libstone-nand 6
```

The decimal argument encodes outputs for 00, 01, 10 and 11 starting at the
least significant bit. The grammar is `B ::= x | y | nand(B, B)`. Equal truth
tables are interchangeable under NAND. Keeping one expression per table bounds
the search at two terminals and 256 ordered input pairs.

## Typed synthesis

Call `grammar::synthesize(g, root, accept, cost, budget, hash, equal, max_depth)`.
The optional final argument bounds derivation depth. Terminals have depth zero.
Search indexes reachable productions and processes one depth at a time.
Each tuple is assigned to its first operand from the newest layer, so repeated
holes and mutually recursive rules need no duplicate tuple visits. Hash and
equality operate per hole. Equivalent terms must be interchangeable for
construction and acceptance. The first accepted root has minimum depth under
these assumptions. Cost limits individual constructions and does not rank them.

Each build uses a step and charges its candidate cost, including duplicate
outputs. Work covers indexing, scanning rules, tuple bounds and argument copies.
A pending construction beyond the depth bound or a budget cutoff yields
`Limit`. A layer with no new values yields `Exhausted` for the supplied
identity relation. An invalid root or wrong builder output type yields `Error`.
Builders supply the construction semantics. Use `derives` separately to check
a term against the splitters.

## Search accounting

- Enumeration charges distinct candidates on insertion. Goal search charges
  generated steps once on selection. Its initial goal consumes one step only.
  Both frontiers preserve insertion order among equal priorities.
- Tree induction charges work per leaf comparison and predicate row. Identical
  branches may be reused. CEGIS charges batch work and queries each identity once.
- Inductive validation keeps looking for a definitive refutation after an
  undecided or unsupported row. A refutation resolves that candidate.
- Interrupted repair can return the best accepted candidate so far. Inspect
  the status before using it. Unresolved alternatives prevent a minimum claim.
- Finite products and version-space joins use iterative prefix traversal.
  Zero domains yield one empty tuple. An empty domain yields no tuples.
  A cutoff can leave partial output with status `Limit`.

## Including the headers

Every `firestone/libsynth/*.hpp` file is independently includable and includes
only `common.hpp` from this directory (plus standard-library headers and, where
needed by `SmtLib2Solver.hpp`, minimal `<smtlib2/...>` headers). No header
includes another local LibSynth header. `common.hpp` itself includes only
standard-library headers. Include exactly the individual headers you use.
Root vocabulary lives in `libstone::firestone::synth`; algorithm headers use
distinct nested namespaces so they can be combined without symbol collisions.

The caller owns candidate representation, types, identity/hash/equality, cost,
semantics, grammar membership, examples, parsing, rendering, transport, model
decoding, witness replay, and proof checking. Algorithm templates take these
policies, a `Budget`, and any required transport explicitly; no default
hash/equality, evaluator, candidate cost, renderer, deadline, solver, logic, or
output language is supplied.

## Header responsibility map

| Header | Namespace (under `synth`) | Library responsibility | Caller obligation |
| --- | --- | --- | --- |
| `common.hpp` | root | Statuses (`SearchStatus`, `Verification`, `SmtStatus`, `SynthesisReply`), `Evidence`, explicit `Budget`, `Meter<Clock>`, `Trace`, `Outcome`, `Check`, `CandidateSet`, `Provenance`, raw `SmtResponse`/`SmtBinding`, `Certificate`, status/evidence names and non-lossy combinators. | Interpret payloads; supply identity, clock, costs, and evidence. `Budget` has no default constructor; zero means no work. `Meter::consume(Tick, amount)` is the only accounting primitive, and `Tick::Candidate` uses the caller's cost. |
| `HoleTypes.hpp` | `grammar` | Typed production registry, `synthesize` and `derives` membership check using caller-supplied `TypeOf`, `TypeEqual`, `split`, and `build`. | Define types, productions, child extraction and node construction. `Accepted` means grammar membership under the supplied splitters, nothing more. |
| `ProofExtraction.hpp` | `proof` | Replay caller-owned derivation steps and wrap a successful replay in a `Certificate`. | Supply `apply`, `serialize`, format/checker/claim, and semantic scope. Replay checks that replay only; it is not semantic equivalence or totality. |
| `AttributeGrammar.hpp` | `attributes` | Bounded evaluation of inherited/synthesized attributes from caller callbacks. | Own tree shape, child order, inherited/synthesized equations, cycles, joins and attribute meaning. |
| `BottomUpEnumeration.hpp` | `enumeration` | Cost-ordered bounded frontier search with explicit `cost`, `expand`, `accept`, `hash`, `equal`, and `Budget`; `first` and `collect` use `CandidateSet`. | Define finite seeds, expansions, candidate identity, cost and acceptance. There is no grammar type or evaluator in this header. |
| `TypeDirectedSynthesis.hpp` | `goal` | Bounded expansion of caller-defined goals and completed `Step` results; deduplicates goals and candidates with explicit policies. | Define `Goal`, `Candidate`, expansion, acceptance, both identity relations, and the cost on each `Step`. The library does not invent a cost. |
| `DecisionTree.hpp` | `tree` | Bounded recursive induction from caller rows, predicates, leaves, hold/agree/branch callbacks, cost, and identity. | Own predicates, labels, candidate construction and costs. A learned tree is not a semantic proof. |
| `VersionSpaceAlgebra.hpp` | `vsa` | Materialized finite spaces with insert, set operations, filtering, and bounded `join`. | Supply identity and `build`. A `Limit` result may carry a partial space; document that bound. |
| `InductiveSynth.hpp` | `induction` | Bounded example validation (`validate`) and finite-candidate search (`find`). `agrees` returns `Verification`; A refuted `validate` call returns the candidate as its witness. | Own examples, candidate semantics and validation scope. Success is bounded validation over supplied rows, not universal correctness. |
| `CEGIS.hpp` | `cegis` | Counterexample-guided loop over an explicit generator/oracle with caller-supplied candidate and counterexample identity. | Generate candidates, classify them in `OracleAnswer`, and provide real witnesses on `Refuted`. Only `Accepted` with a candidate is `Found`. |
| `RefinementCalc.hpp` | `refine` | Verify one candidate over supplied finite states; construct bounded Cartesian-product rows. | Supply `check`, domains and `make_row`. Empty products are reported honestly; a row cap is `Limit`/`Unknown`, never `Accepted`; validity never extends beyond supplied states. |
| `ProgramRepair.hpp` | `repair` | Choose the lowest-cost accepted patched candidate from explicit patches without mutating the original. | Define sites/patches as supplied candidates, `apply`, `validate`, cost and identity. All tests and semantics are caller-owned. |
| `SmtTypes.hpp` | `smt_wire` | Raw wire classification (`sat`, `unsat`, `unknown`, `unsupported`, `(error ...)`, malformed/empty replies) and raw `(name raw-value)` model-pair parsing. No SMTLIB2 include and no value semantics. | Decode typed values, supply provenance, and set/record options. The library never invents missing bindings or assumes a logic. |
| `SmtLib2Solver.hpp` | `smt_session` | Optional **explicitly constructed** in-process Headstone SMTLIB2 transport with caller `Limits` and `Provenance`; may include minimal `<smtlib2/...>` headers. | Construct it deliberately and supply limits/provenance; no other header selects it. It does not spawn a process or choose a default solver/logic. Only `Sat` with every requested raw binding sets `model_complete=true`; a model after `Unknown` is not a sound witness. |
| `SymbolicRefinement.hpp` | `symbolic` | Generic query/transport/witness/replay orchestration: `build_query`, `transport`, `decode`, `replay`. No fixed script, expression language, or local solver header. | Own the script, transport, model decoding and replay. `Unsat` is at most `Accepted`/`SolverClaim` scoped to the encoding; `Sat` becomes `Refuted` only after decode and replay. |
| `SyGuS.hpp` | `sygus_wire` | Optional SyGuS-IF request rendering, reply classification, and `accept` after caller decode/validate. Explicit version, logic, feature set, grammar and constraints are required. | Own declarations, grammar, constraints, candidate decoding and validation. `infeasible` stays `ClaimedInfeasible`; `fail` stays `Fail`; neither is `Exhausted`, `Found`, or impossibility. No source/C++ emitter is provided. |

## Explicit policies

Use `Budget::bounded(steps, candidates, max_cost, work, solver_calls)` or
`Budget::until(deadline, steps, candidates, max_cost, work, solver_calls)`;
there is no implicit budget, and zero is a real budget. Algorithms use a steady clock. Direct meter users can inject a clock. `Meter<Clock>::consume(Tick, amount)` records `Limit` when a
cap/deadline is exceeded. `max_cost` is in caller-defined units. Every
deduplicating algorithm requires explicit hash and equality callables. A
`Found` result requires an actual candidate plus `Meter::mark_found()` or the
`make_outcome` promotion from `Exhausted`; it is never synthesized from an
inconclusive status.

## Status and evidence rules

`Unknown`, `Limit`, and `Exhausted` are never success. A solver timeout or an
unsupported query is never `Sat`, `Unsat`, `Valid`, `Accepted`, or `Found`.
`Exhausted` means the supplied finite space was exhausted, not impossibility.

| Event | Honest result |
| --- | --- |
| Candidate accepted by the caller's validator | `SearchStatus::Found` / `Verification::Accepted` with the caller's evidence. |
| Finite supplied space exhausted | `SearchStatus::Exhausted`, not impossibility. |
| Explicit budget/deadline/cap reached | `Limit`; a partial result must be labeled as partial. |
| SMT `unknown`, `unsupported`, `(error ...)`, timeout, malformed reply, missing or incomplete model | `Unknown`, `Unsupported`, `Error`, `TransportFailure`, or `ParseError`; never `Sat`, `Unsat`, `Accepted`, or `Found`. |
| SMT `sat` with a complete raw model | A raw `SmtResponse` only. Caller decode and replay may decide `Refuted`. |
| SMT `unsat` without a checked certificate | `SolverClaim` at most, scoped to the caller's encoding; never `CheckedCertificate`. |
| SyGuS `infeasible` | `ClaimedInfeasible`, not a proof of impossibility. |
| SyGuS `fail` | `Fail`, not `Exhausted` or impossibility. |

For bounded in-process synthesis, include `<smtlib2/sygus.hpp>` and pass
`sygus_wire::render(request)` to `smtlib2::sygus::solve`. Its typed result
reports a replayed solution, finite grammar exhaustion, a limit, or an
unsupported request. To use the ordinary wire acceptance path, pass
`smtlib2::sygus::render(result)` to `sygus_wire::accept` with your own candidate
decoder and validator. That path intentionally treats an `infeasible` string
as a claim, even when the typed result was stronger. See
[SMTLIB2's SyGuS scope](../../headstone/SMTLIB2/README.md#optional-sygus-synthesis)
for supported requests and limits. No transport is selected by default.
| Grammar derivation replay succeeds | Narrow `CheckedCertificate` for that replay, never semantic equivalence. |
| C++ backend in the companion `spellgen-ls` generator | Only when the caller explicitly asks for it; LibSynth itself never emits C++. |

`Evidence` distinguishes `Bounded` (a finite check), `SolverClaim` (an
unvalidated scoped solver answer), `CheckedCertificate` (a replay succeeded under
its declared checker/claim/assumptions), and `TrustedAssumption` (a caller
assertion). `None` establishes no claim. Do not collapse these into a Boolean
"verified". A `Certificate` carries `format`, `checker`, `claim`, `payload`, and
`assumptions`; its scope is part of the claim.

## Example: a caller-defined dialect

There is no umbrella include. A caller includes each individual header it uses,
for example:

```cpp
#include "common.hpp"
#include "InductiveSynth.hpp" // only if this caller uses induction::find
```

`examples/custom_dialect.cpp` needs only `common.hpp`. It defines its own tiny
stack-program candidate language, identity, cost, interpreter, verifier,
renderer and bounded search using `Meter<Clock>`, `CandidateSet`,
`make_outcome`, and an explicit injected clock and `Budget`. No default policy
is used. An abridged excerpt shows the boundary:

```cpp
#include "common.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace synth = libstone::firestone::synth;

// This dialect belongs to the caller, not to LibSynth.
enum class Op { LoadX, Add };
struct Instruction { Op op; long long immediate = 0; };
struct Candidate { std::vector<Instruction> program; };
struct Row { long long input; long long output; };

std::optional<long long> evaluate(const Candidate&, long long);

synth::Verification agrees(const Candidate& candidate, const Row& row) {
    const auto value = evaluate(candidate, row.input);
    if (!value) return synth::Verification::Undecided;
    return *value == row.output ? synth::Verification::Accepted
                                : synth::Verification::Refuted;
}

std::string render(const Candidate&); // caller-owned abstract notation

// find_bounded is a caller-owned template in the full source. It receives a
// clock, Agrees, Cost, Hash, Equal and Budget explicitly, and never promotes
// Unknown, Limit or Exhausted to Found.
template<class Clock, class Agrees, class Cost, class Hash, class Equal>
synth::Outcome<Candidate> find_bounded(std::span<const Candidate>,
                                       std::span<const Row>, Clock, Agrees,
                                       Cost, Hash, Equal, synth::Budget);
```

The full example supplies real evaluator/renderer bodies, a finite candidate
space, and `Budget::bounded(64, 32, 8, 256, 0)`. It prints caller-owned
notation such as `(prog (load x) (add 1))`; it does not emit C++. It also
checks that a finite space with no accepted candidate reports `Exhausted`, that
an undecided row reports `Unknown`, and that a zero budget reports `Limit`; none
is reported as success. Parsing candidate text, validating grammar membership,
decoding a model, and rendering into a target/output language remain caller
choices; no header makes them.

## Build and test

Build the example outside the repository with the individual headers:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror \
  -Ifirestone/libsynth \
  firestone/libsynth/examples/custom_dialect.cpp -o /tmp/libstone-custom-dialect
/tmp/libstone-custom-dialect
```

To check that every header stands alone, including the optional SMTLIB2
transport's include path:

```sh
for h in firestone/libsynth/*.hpp; do
  printf '#include "%s"\nint main(){}\n' "$(basename "$h")" \
    > /tmp/libstone-header-probe.cpp
  g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror \
    -Ifirestone/libsynth -Iheadstone/SMTLIB2/include \
    /tmp/libstone-header-probe.cpp -fsyntax-only || exit 1
done
```

Focused CMake tests and the generated standalone-header/contract checks use a
build directory outside the repository:

```sh
cmake -S . -B /tmp/libstone/libsynth-build \
  -DLIBSTONE_BUILD_COMPONENTS=OFF -DLIBSTONE_BUILD_FIRESTONE=ON \
  -DLIBSTONE_BUILD_TESTS=OFF -DLIBSTONE_BUILD_TOOLS=OFF \
  -DFIRESTONE_BUILD_SYNTH_TESTS=ON
cmake --build /tmp/libstone/libsynth-build -j
ctest --test-dir /tmp/libstone/libsynth-build \
  -R '^firestone\.synth\.' --output-on-failure
```

Each focused test uses a tiny caller-defined candidate type and includes only
individual headers. The CMake contract check rejects local includes other than
`common.hpp`, umbrella references, uppercase `Common.hpp`, and
`NaturalSynthesis.hpp`. There are no external-solver or benchmark CMake options,
and no external solver is required for the focused tests.

## Further reading

1. **The SyGuS Language Standard Version 2.1** — <https://sygus-org.github.io/assets/pdf/SyGuS-IF_2.1.pdf>
2. **The SMT-LIB Standard, Version 2.6** — compiled reference: <https://raw.githubusercontent.com/SMT-LIB/SMT-LIB-2/main/smt-lib-reference.pdf>; operational-semantics source: <https://raw.githubusercontent.com/SMT-LIB/SMT-LIB-2/main/Reference/operational-semantics.tex>
3. R. Alur et al., **Syntax-Guided Synthesis** (FMCAD 2013) — <https://www.cis.upenn.edu/~alur/SyGuS13.pdf>
4. A. Solar-Lezama, **Program Synthesis by Sketching** (thesis) — <https://people.csail.mit.edu/asolar/papers/thesis.pdf>; **The Sketch Programmers Manual** — <https://people.csail.mit.edu/asolar/manual.pdf>
5. A. Polozov and S. Gulwani, **FlashMeta: A Framework for Inductive Program Synthesis** — <https://www.microsoft.com/en-us/research/wp-content/uploads/2018/01/oopsla2015-flashmeta.pdf>; PROSE DSL tutorial — <https://raw.githubusercontent.com/microsoft/prose/main/dsl-samples/tutorial/Readme.md>
6. R. Tate et al., **Equality Saturation: A New Approach to Optimization** — <https://arxiv.org/pdf/1012.1802>; M. Willsey et al., **egg: Fast and Extensible Equality Saturation** — <https://arxiv.org/pdf/2004.03082>; egg source — <https://github.com/egraphs-good/egg>
7. **The Rosette Guide**, solver queries and solutions — <https://docs.racket-lang.org/rosette-guide/ch_essentials.html>; <https://docs.racket-lang.org/rosette-guide/sec_solvers-and-solutions.html>
8. D. Neider, P. Garg, P. Madhusudan, **ICE-DT: Synthesizing Invariants using Implications and Decision Tree Learning** — <https://raw.githubusercontent.com/SyGuS-Org/sygus-org.github.io/master/comp/2015/ICE-DT.pdf>
9. **Angelix manual** — <https://raw.githubusercontent.com/msv-lab/angelix/master/doc/Manual.md>
10. **cvc5 Proof Production** — <https://cvc5.github.io/docs/latest/proofs/proofs.html>; **JastAdd 2.4.0 Reference Manual** — <https://jastadd.cs.lth.se/web/documentation/reference-manual.php>
