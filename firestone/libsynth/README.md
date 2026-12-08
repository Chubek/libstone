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
| `SymbolicRefinement.hpp` | `export_refinement_smt`, `verify_symbolic_refinement`, and `synthesize_symbolic_refinement` check contracts over all typed inputs using a caller-supplied SMT solver |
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
  It does not impose a time limit on caller predicates, oracle callbacks, or
  the cost of reviewing a caller-supplied example set. `Exhausted` means no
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
- SyGuS uses SMT mathematical `Int`, not checked machine arithmetic. Every
  imported candidate must belong to the supplied grammar and pass the supplied
  examples under LibSynth's evaluator. This is not a guarantee of
  equivalence outside those examples. The library does not spawn a solver;
  feed the export to a SyGuS 2 solver and hand the reply back to
  `import_sygus`. Export omits productions that cannot contribute to a
  start term within LibSynth's node limit. The reader accepts a single
  prefix `define-fun` for `target`; it does not support full SMT-LIB syntax (`let`, quoted symbols,
  helper definitions, or solver-specific rewrites outside the grammar).
- Version spaces are materialized (not compressed) and may be partial when
  enumeration hits `Limit`. Repair may return a passing best-so-far result
  under `Limit`. Program repair is over the explicit sites and substitutions,
  not source-language editing.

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
