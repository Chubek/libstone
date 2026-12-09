# Firestone LibSynth

LibSynth is a dependency-free C++20 library for bounded, typed program synthesis.
Link the CMake interface target `Firestone::synth` and include `LibSynth.hpp`
(or any individual header). This target is independent of Firestone's C++17
aggregate. The API is in `libstone::firestone::synth`.

## Example: synthesize an integer successor

```cpp
#include <LibSynth.hpp>
#include <iostream>

int main() {
    using namespace libstone::firestone::synth;
    auto result = synthesize_natural(R"(
Given Int x.
Return Int.
Use constants 1.
Allow add.
For -4, expect -3.
For 2, expect 3.
For 5, expect 6.
)", {3, 1000, 100}, Strategy::TypeDirected);
    if (result.status != SearchStatus::Found) return 1;
    std::cout << term_text(result.term) << '\n'; // (+ i0 1)
}
```

This controlled-English frontend accepts one sentence per line, blank lines,
and comments whose first non-whitespace character is `#`. `Given` takes
comma-separated `Int name` or `Bool name` entries (or `no inputs`); `Return`
states one result sort. Optional `Use constants` and `Allow` sentences follow
in either order; `Use no constants` and `Allow no operators` are also accepted.
Allowed operator words are `add`, `subtract`, `multiply`,
`equal`, `less`, `at most`, `not`, `and`, `or`, and `if`. Input
values in each `For …, expect …` sentence are positional. There are no
implicit operators or constants. The parser does not reinterpret arbitrary
prose, and parse failures carry source line numbers.

## API guide

| Header | Entry points |
| --- | --- |
| `Common.hpp` | Immutable `Expr` terms, type validation, printing and checked evaluation |
| `HoleTypes.hpp` | Typed `Grammar` nonterminals, leaf/operator productions and `derives` |
| `BottomUpEnumeration.hpp` | `enumerate_bottom_up` with a visitor in increasing tree size |
| `TypeDirectedSynthesis.hpp` | `enumerate_typed` and `synthesize_typed` expand only needed goals; `enumerate_candidates` dispatches by strategy |
| `RefinementCalc.hpp` | `verify_refinement` checks a pre/postcondition on a finite Cartesian domain; `synthesize_refinement` searches a grammar for a term that satisfies it |
| `SymbolicRefinement.hpp` | Export/check contracts, extract evaluator-checked input witnesses, or use `symbolic_reference_oracle` with CEGIS |
| `InductiveSynth.hpp` | `synthesize_examples` for input/output observations, using either search strategy |
| `CEGIS.hpp` | `cegis` accepts a caller's verification oracle and learns from witnesses; `finite_reference_oracle` is one implementation |
| `DecisionTree.hpp` | `learn_decision_tree` builds an if-then-else tree from caller-supplied predicates and leaves |
| `VersionSpaceAlgebra.hpp` | Explicit finite version spaces with union, intersection, difference, observation filtering and operator join |
| `AttributeGrammar.hpp` | `evaluate_attributes` for inherited and synthesized L-attributed equations (including Boolean attributes) over expression occurrences |
| `ProofExtraction.hpp` | `extract_derivation` and `check_derivation` for replayable grammar-membership proofs |
| `SyGuS.hpp` | `export_sygus` emits SyGuS 2 for examples; `import_sygus` checks a solver's returned program |
| `ProgramRepair.hpp` | `repair_program` searches typed single-subtree edits and checks failure/regression examples |
| `NaturalSynthesis.hpp` | `parse_natural_problem` and `synthesize_natural` for the controlled frontend above |

## Semantics and limitations

- `Int` is signed 64-bit with **checked** overflow. Ill-typed or missing
  accessed inputs and arithmetic overflow produce no value. `and`, `or` and
  `ite` short-circuit. Validate an entire parameter signature with
  `well_typed` and `conforms` when needed.
- `SearchBudget` bounds tree size (up to `Expr::max_nodes`, currently 65,535),
  grammar analysis and enumeration work, and retained terms. Expression depth
  has an independent limit of `Expr::max_depth` (128). Both strategies skip productions
  that cannot appear in a root term within the size bound.
  Search can also have an absolute `steady_clock` deadline. Enumeration polls
  between work units and after a candidate callback; symbolic search counts
  each solver query separately and reports it as `SearchResult::solver_calls`.
  The default symbolic cap is 256 calls; set `max_solver_calls` to change it.
  A symbolic reference oracle takes its own budget for its entire lifetime;
  CEGIS also has a separate candidate-oracle budget. Deadlines do not interrupt
  a blocking callback: configure an appropriate timeout in the transport.
  Enumerators deduplicate by cached structural fingerprint with structural
  equality on collisions, not by formatting terms. `Exhausted` means no
  candidate in the searched fragment and bounds, not an unbounded impossibility
  proof. `Limit` means a resource limit blocked completion. `Unknown` is an
  undecided oracle/solver result, never evidence of success.
- A refinement input domain lists allowed values per parameter. A domain
  with no parameters contains one empty tuple; an empty coordinate yields
  no tuples. `applicable` distinguishes vacuous validity from a check with
  testable states. The postcondition sees the result as its last parameter.
  Validity is only over the supplied domain. `synthesize_refinement` applies
  its row limit per candidate, and an undefined predicate or incomplete check
  cannot establish validity. A definite counterexample takes precedence over
  an undefined earlier row. CEGIS trusts the oracle's scope; a later witness
  can rule out a previously undecided candidate. Both APIs accept either
  enumeration strategy.
- Symbolic refinement checks the complete signed 64-bit and Boolean input
  domains. The exported SMT-LIB uses bit-vectors with explicit signed overflow
  checks and preserves short-circuit evaluation. Pass a callable that submits
  each script to an SMT solver and maps its answer to `SmtStatus`. A satisfiable
  violation query refutes the candidate; validity requires an unsatisfiable
  violation query and, when present, an unsatisfiable undefined-predicate query.
  Solver timeouts should return `SmtStatus::Unknown`. Symbolic synthesis still
  searches the supplied grammar within the selected search budget.
- Default SyGuS export pairs signed 64-bit/Boolean values with a definedness
  bit (BV65/BV2). It uses the same checked operation formulas as symbolic
  refinement, so overflow and lazy branches behave like the evaluator. Example
  arguments and outputs carry a true definedness bit. This is a bounded-language
  bridge, not a proof over all inputs: imported candidates are decoded, checked
  against the grammar and expression limits, and replayed on every example.
  Use `SygusSemantics::MathematicalInt` explicitly on **both** export and import
  for the old mathematical-integer wire format. That format can propose
  candidates that fail checked evaluation.
- Checked SyGuS replies must preserve helper applications and literal widths.
  The importer handles prefix definitions with `#b` and indexed bit-vector
  literals, but rejects unsupported normalizations such as `let`, helper
  inlining, and out-of-grammar rewrites rather than accepting an approximation.
- Version spaces are materialized (not compressed) and may be partial when
  enumeration hits `Limit`. Repair may return a passing best-so-far result
  under `Limit`. Program repair is over the explicit sites and substitutions,
  not source-language editing.

## Pass real models to CEGIS

Use `symbolic_reference_oracle(signature, reference, solver, budget)` with
`cegis`. The transport accepts a complete SMT-LIB query through
`(check-sat)` and the input-symbol names. After a `sat` reply, request
`(get-value (...))` on that solver session only if names are present.
Return `SmtModelAnswer` with values in the requested order, interpreting
64-bit bit-vectors as signed two's-complement and Booleans as Booleans.
LibSynth replays every witness against the evaluator and rejects a missing,
ill-typed, or non-refuting model. `verify_symbolic_refinement_with_witness`
applies that same rule to a contract check.

A partial reference can refute a candidate at an input where the reference is
defined; it cannot establish full equivalence. Solver timeouts should be
reported as `Unknown`, while exhausting the library's call budget reports
`Limit`. The library starts no external processes. The test driver
[`examples/solver_probe.cpp`](examples/solver_probe.cpp) demonstrates a
Boolean guard learned with two real witnesses. It is not a dependency on
XenuSynth or a change to that project's integer semantics.

## Run the focused tests

From the repository root:

```sh
cmake -S . -B build/libsynth \
  -DLIBSTONE_BUILD_COMPONENTS=OFF -DLIBSTONE_BUILD_FIRESTONE=ON \
  -DLIBSTONE_BUILD_TESTS=OFF -DLIBSTONE_BUILD_TOOLS=OFF \
  -DFIRESTONE_BUILD_SYNTH_TESTS=ON
cmake --build build/libsynth -j
ctest --test-dir build/libsynth -R '^firestone\.synth\.' --output-on-failure
```

Installing Firestone also installs these headers and exports
`Firestone::synth` for projects using `find_package(Firestone CONFIG REQUIRED)`.

### Optional real-solver checks and benchmark

Configure the focused build with `-DFIRESTONE_SYNTH_SOLVER_TESTS=ON` and
`-DFIRESTONE_BUILD_SYNTH_BENCHMARK=ON` to include Z3/cvc5 integration and
the standalone benchmark. Make sure both solver binaries are on `PATH`
(or set `FIRESTONE_SYNTH_Z3` and `FIRESTONE_SYNTH_CVC5` to their paths).
Rerun the same build and CTest commands. Run
`build/libsynth/firestone/libsynth/firestone_synth_benchmark` to compare
candidate and retained counts, abstract work, and elapsed time.
