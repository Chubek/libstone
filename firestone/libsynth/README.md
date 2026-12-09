# Firestone LibSynth

LibSynth is a header-only C++20 library for bounded, typed program synthesis.
Link the CMake interface target `Firestone::synth` and include `LibSynth.hpp`
(or any individual header). The target links the in-tree, header-only
`Headstone::SMTLIB2` interface for its default solver and remains independent
of Firestone's C++17 aggregate. The API is in `libstone::firestone::synth`.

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
| `SmtTypes.hpp` | Shared solver status, query and model-answer types |
| `SmtLib2Solver.hpp` | In-process Headstone SMTLIB2 adapter with status-only and model-answer call signatures |
| `SymbolicRefinement.hpp` | Export/check contracts, extract evaluator-checked input witnesses, or use `symbolic_reference_oracle` with CEGIS; no-solver overloads use the in-tree adapter |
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
- Symbolic refinement ranges over the complete signed 64-bit and Boolean input
  domains; a definitive solver answer applies to that domain, not just to
  examples. The exported SMT-LIB uses bit-vectors with explicit signed overflow
  checks and preserves short-circuit evaluation. The built-in `SmtLib2Solver`
  executes each exported QF_BV script with an in-tree `smtlib2::Session`, so
  the default path starts no external process. You may still pass a callable
  that submits each script to another SMT solver and maps its answer to
  `SmtStatus`. A satisfiable violation query refutes the candidate; validity
  requires an unsatisfiable violation query and, when present, an unsatisfiable
  undefined-predicate query. SMTLIB2's bounded backend returns `unknown` for
  some checked 64-bit arithmetic scripts; those answers remain
  `Verification::Unknown`, never `Valid`. Solver timeouts should return
  `SmtStatus::Unknown`. Symbolic synthesis still searches the supplied grammar
  within the selected search budget.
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

### Finite-domain checks

A zero-parameter domain contains one empty tuple, so a check actually visits
it. An empty coordinate makes the Cartesian product empty: there are no
testable states, and the result is vacuously `Valid` with `checked == 0` and
`applicable == 0`. Validity never extends to values outside the supplied
domain. `checked` includes rows where the precondition is false; `applicable`
counts only rows on which the candidate is tested. `max_rows` is per candidate
in `synthesize_refinement`; stopping before the product is exhausted yields
`Unknown` unless a definite counterexample was found first. An undefined
precondition, result, or postcondition leaves that row undecided, and a later
definite counterexample takes precedence. An incomplete or undefined check
cannot establish validity.

### Status boundaries

`SmtStatus` is a per-script answer. `Sat` means the asserted violation or
undefinedness has a model, `Unsat` means the solver established that the
asserted formula has no model, and `Unknown` means the solver gave no
determination. Validity needs `Unsat` on the violation query and, when present,
`Unsat` on the separate undefined-predicate query; `Sat` on the latter makes
the candidate `Unknown`, not `Valid`. A timeout, unsupported construct,
resource exhaustion, missing model, or malformed response is `Unknown`. For
witness APIs, a `Sat` answer must supply requested values in `x0`, `x1`, ...
order, except that an empty signature has no names and needs no values;
`Unsat` and `Unknown` must not carry a model. LibSynth rejects invalid status
values, ill-typed or mis-sized models, and witnesses that do not replay as
counterexamples; the built-in adapter additionally checks model widths, names
and binding counts.

`Verification` is a decision about one candidate over the chosen domain;
`SearchStatus` is a decision about a bounded search. `Exhausted` means
enumeration reached its natural end within the grammar and bounds without
finding a solution; it is not an unbounded impossibility proof. `Limit` means a
deadline, work, retained-term, solver-call, or oracle cap stopped a search
before it completed. `Unknown` means an oracle or solver left at least one
candidate undecided, or an undefined predicate prevented a proof; a
finite-domain row cap also leaves a candidate `Unknown` and can make the search
`Unknown`. `OracleAnswer::limited` is the resource-limit case, not a logical
answer. None of those three statuses is `Valid` or `Found`.

### Built-in SMTLIB2 fragment

`SmtLib2Solver` runs one fresh `smtlib2::Session` for each self-contained QF_BV
script. The emitted fragment uses `(set-logic QF_BV)`, `declare-fun xN () (_ BitVec 64)`
or `Bool`, nullary `define-fun tN`, signed comparisons, Boolean connectives,
`ite`, and checked `bvadd`/`bvsub`/`bvmul` with 65-/128-bit `sign_extend`
intermediates and `(_ extract 63 0)`. Signed integers are 64-bit
two's-complement; integer literals use `(_ bvN 64)`. Witness scripts prepend
`(set-option :produce-models true)` and request the named `xN` symbols from the
same session only after `sat`. The adapter accepts ordered Boolean (width 0)
and integer (width 64) values and rejects unsafe or duplicate names, missing
models, and mismatched widths or counts; LibSynth rejects a model on a
non-`Sat` answer. `SatLimits` and `max_variables` are configurable resource
bounds, not completeness switches.

Headstone SMTLIB2 is a bounded QF_BV foundation, not a complete SMT-LIB
implementation or production solver. Its bit-blasted DPLL path has a shared
structural work budget and a 65,535-gate cap; exhausting either reports
`unknown` / `BV work limit`. The tested generated `x+1` and `x*x`
checked-arithmetic scripts are undecided by this adapter. Errors, unsupported
constructs, missing check responses and resource limits map to
`SmtStatus::Unknown`; no external process or link library is involved. It does
not accept SyGuS `set-logic BV`, `synth-fun`, or `check-synth` scripts. The
`export_sygus`/`import_sygus` pair uses a separate wire protocol that needs a
SyGuS-capable external solver; LibSynth's own enumeration needs none.
Including `SymbolicRefinement.hpp` directly also includes the default adapter
and its `Headstone::SMTLIB2` headers; `Firestone::synth` supplies their include
path. `Common.hpp` and `SmtTypes.hpp` remain solver-independent.

## Pass real models to CEGIS

The no-solver overloads of `verify_symbolic_refinement`,
`verify_symbolic_refinement_with_witness`, `synthesize_symbolic_refinement`,
and `symbolic_reference_oracle` construct an in-tree `SmtLib2Solver`; no
transport needs to be supplied. `cegis` always takes an oracle argument; pass
the default symbolic oracle to it, or supply another oracle. To use another
solver, call `symbolic_reference_oracle(signature, reference, solver, budget)`.
An external transport accepts a complete SMT-LIB query through `(check-sat)`
and the input-symbol names. After a `sat` reply, request `(get-value (...))` on that
solver session only if names are present. Return `SmtModelAnswer` with values
in the requested order, interpreting 64-bit bit-vectors as signed
two's-complement and Booleans as Booleans. LibSynth replays every witness
against the evaluator and rejects a missing, ill-typed, or non-refuting model.
`verify_symbolic_refinement_with_witness` applies that same rule to a contract
check.

A partial reference can refute a candidate at an input where the reference is
defined; it cannot establish full equivalence. Solver timeouts should be
reported as `Unknown`, while exhausting the library's call budget reports
`Limit`. The built-in solver uses an in-process `Session`; the library starts
no external processes. The optional test driver
[`examples/solver_probe.cpp`](examples/solver_probe.cpp) demonstrates the
external-adapter transport with two real witnesses. It is not a dependency on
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

Installing Firestone also installs these headers, exports `Firestone::synth`,
and resolves the installed `SMTLIB2` package through `FirestoneConfig.cmake`.
A consumer using `find_package(Firestone CONFIG REQUIRED COMPONENTS synth)`
needs no explicit `find_package(SMTLIB2)` call.

### Optional external-solver adapter checks and benchmark

The default focused tests use the in-tree SMTLIB2 solver and require no Z3 or
cvc5. Configure with `-DFIRESTONE_SYNTH_SOLVER_TESTS=ON` to add optional
external-adapter compatibility checks, and with
`-DFIRESTONE_BUILD_SYNTH_BENCHMARK=ON` for the standalone benchmark. Make
sure both solver binaries are on `PATH` (or set `FIRESTONE_SYNTH_Z3` and
`FIRESTONE_SYNTH_CVC5` to their paths). Rerun the same build and CTest
commands. Run
`build/libsynth/firestone/libsynth/firestone_synth_benchmark` to compare
candidate and retained counts, abstract work, and elapsed time.
