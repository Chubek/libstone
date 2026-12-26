# LibRepair

A C++17 program-repair toolkit in `firestone::repair`. LibDiag owns diagnostics,
source snapshots, concrete transactions, applicability and validation dispatch;
LibRepair implements algorithms to propose and rank possible changes. The
language frontend still owns ASTs, token payloads, scope, rendering, and
the meaning of application-specific contracts.

```cmake
find_package(Firestone 0.1 CONFIG REQUIRED COMPONENTS repair)
target_link_libraries(my_frontend PRIVATE Firestone::repair)
```

Include `<librepair/LibRepair.hpp>` (also available from `<Firestone.hpp>`).
An optional separate C++20 target `Firestone::repair_synth` provides
`<librepair/synth/SynthBridge.hpp>`. It invokes LibSynth's actual bounded
program-repair selector without requiring C++20 in the core aggregate.

## Methods and interfaces

| Header | Algorithm / public entry point |
| --- | --- |
| Common.hpp | Search limits, reports, statuses, LibDiag candidate factory |
| EditDistance.hpp | Unit-cost Levenshtein / restricted adjacent-transposition distance |
| TypoRepair.hpp | Type- and scope-aware identifier repair, `repair_typo`, `typo_provider` |
| RuleRepair.hpp | Diagnostic-specific rule bank, predicates and transformations, `RuleBank::provider` |
| TokenRepair.hpp | Bounded minimum-unit-cost token-sequence repair using LibLR recognition; `repair_tokens`, `token_provider` |
| RewriteRepair.hpp | Single-step structural matching/substitution via LibRewrite at mapped subtrees; `repair_rewrites`, `rewrite_provider` |
| FaultLocalization.hpp | Ochiai, Tarantula, Jaccard, DStar2 coverage-based fault ranking |
| PatchComposition.hpp | Compatible multi-site edit composition, at most one alternative per choice group |
| MutationRepair.hpp | Enumerate frontend-selected mutations, optionally combine across independent sites |
| ConstraintRepair.hpp | Weighted soft-constraint subset search, solver/checker oracle, `constraint_provider` |
| ExpressionRepair.hpp | Bottom-up finite typed expression synthesis from examples, checked integer arithmetic |
| Minimization.hpp | Validation-guided removal of unnecessary edits, one-edit minimality evidence |
| Validators.hpp | Diagnostic-regression heuristic and caller-defined validation cases |
| LibRepair.hpp | Core umbrella |
| synth/SynthBridge.hpp | C++20 selection via actual `libstone::firestone::synth::repair::first` |

## Embedding example

Each provider is a `firestone::diag::RepairProvider`; it can be registered
alongside a Syren, LibSynth, SMT or application-specific provider.

```cpp
#include <librepair/LibRepair.hpp>

using namespace firestone;

diag::RepairReport propose_repairs(
    const diag::SourceManager& sources,
    const diag::Diagnostic& diagnostic,
    repair::NameLookup visible_names,
    diag::RepairValidator compile_and_check,
    diag::RepairValidator regression) {

    repair::RuleBank rules;
    rules.add(repair::literal_rule("missing-semi", "syntax.semicolon",
                                  "", ";", "insert missing semicolon",
                                  diag::Applicability::MachineApplicable));

    diag::RepairEngine engine;
    engine.add_provider("fixits", diag::diagnostic_fix_provider());
    engine.add_provider("rules", rules.provider());
    engine.add_provider("typos", repair::typo_provider(std::move(visible_names)));
    engine.add_validator("compile", std::move(compile_and_check));
    engine.add_validator("regression", std::move(regression));
    return engine.repair(sources, diagnostic, {64, 128});
}
```

A report ranks candidates by validation state and then cost, edit count and
changed bytes. The engine never modifies source on generation or validation.
A user-selected candidate can be revalidated and applied in memory through
LibDiag's `apply_repair`; newly synthesized, mutated or rewritten candidates
use MaybeIncorrect applicability. Validation does not establish programmer
intent, and a passing test suite is not a proof of whole-program correctness.

## Algorithm details

### Typo repair and rules

`edit_distance` uses byte-level optimal string alignment (restricted
Damerau/adjacent transpositions) or ordinary Levenshtein distance if
transposition is disabled. A cell budget bounds the DP. A frontend dealing
with Unicode identifiers can implement a custom metric instead of treating
multi-byte characters as single letters.

`repair_typo` considers only supplied visible names; with an expected type
it filters via existing LibSema conversion rules (exact or optionally
widening, no implicit narrowing). Candidates are ordered by distance, type
rank, scope distance and spelling. `visible_names` adapts LibSema's lexical
symbol table, distinguishing local from outer declarations; a frontend can
supply finer-grained scope distances. Candidate cost is the edit distance.
A literal repair rule requires both an exact diagnostic code and expected
primary-span bytes. A zero-width span plus an empty expected string inserts
text. Other rules can implement arbitrary caller-owned pattern/predicate
logic; the bank previews the concrete edits before proposing them.

### Syntax repair

`repair_tokens` performs layer-by-layer breadth-first search of insertion,
deletion and substitution over a caller-supplied alphabet. The LibLR parser
recognizes the **complete** candidate input using an existing conflict-free
LR table; the original grammar's language is not altered. If it finds a
solution, all strictly cheaper layers have been checked, establishing
minimum unit edit cost within the specified alphabet and bounds. If the
current layer is cut short, `Limit` means same-cost alternatives may be
missing. `AlreadyValid` means no syntax repair is needed. This is a simple
bounded whole-input algorithm, **not CPCT+**. The recognizer does not recover
concrete spelling, trivia, comments, payloads, or source spans.

A `TokenRepairTask` supplies explicit source region, original symbols,
alphabet and callback to render corrected symbols. A provider offers only
concrete changed texts, searching beyond cheaper sequences it cannot render.
The frontend must re-lex and parse the emitted candidate to validate it.
Rendering an entire region is intentional and is
not a guarantee of trivia preservation. Use the smallest complete parsing
region suitable for the language.

### Structural, mutation and multi-location repair

`repair_rewrites` calls LibRewrite's match/substitute on each frontend-
supplied source-mapped subtree. Guards are respected, unchanged and duplicate
replacements are skipped, and the printer may reject an unrenderable term.
This is one transformation per candidate, rather than a global rewrite
fixpoint. A frontend may supply sites selected by its AST traverser.

`localize_faults` computes spectrum suspiciousness from passing/failing test
coverage sets. Sites hit by all failures and no passes rank highly. Scores
are not proof of causal responsibility; DStar2 can be positive infinity;
there is no ranking when no test failed.

`mutate_sites` enumerates alternatives such as replacing an operator,
constant or predicate at explicit sites. It does not randomly mutate bytes
or invent missing language semantics. `compose_repairs` selects at most
one alternative from each choice group; optional groups may be skipped.
The depth bound limits selected groups, and DFS cost is the sum of provider
costs. The transaction is validated against the original snapshot; overlapping,
stale and equivalent changed-file results are discarded. Results are ordered
by cost among those actually found. Truncated DFS is not globally optimal.

### Constraint localization

`localize_constraints` uses a cost-ordered priority queue of soft-constraint
subsets. It passes disabled IDs to a host-defined consistency oracle and
never removes hard constraints. Search edges have nondecreasing cost. The
oracle can wrap a SAT/SMT solver, compiler constraint checker, or specification
checker: Pass means consistent, Fail
means inconsistent, Unknown means not established. The engine returns
minimal accepted-cost sets among explored candidates and explicitly marks
whether the minimum is justified within the configured depth/cost domain.
A cheaper unresolved or omitted state prevents an optimality claim.
Unresolved or truncated equal-cost states can leave the alternatives
incomplete even when `minimum_proven` is true.

These sets localize likely conflicting constraints. The `constraint_provider`
adapter takes a frontend mapping from a relaxation to a concrete fix, skips
unrenderable or invalid proposals, and marks usable fixes MaybeIncorrect. A
frontend must map the sets to actual source edits and recheck all original requirements; simply
dropping a constraint is not a repair. This is not a built-in MaxSMT solver.

### Example-directed expression repair

`synthesize_expression` enumerates a small typed expression DSL from
variables, constants and an explicit operator alphabet. Values are signed
64-bit integers or Booleans. Arithmetic uses LibSema checked integer
operations; an expression that traps on any example is excluded. It
supports arithmetic (+, -, *, /, %, unary -), equality, signed comparisons,
Boolean connectives and conditional selection. All retained subexpressions
are total on every example, even branches not selected by a conditional;
this deliberately omits programs relying on partial subexpressions hidden
by short circuiting. The rendered syntax is C-like; the embedding language
must check that its actual arithmetic and types agree.

Search proceeds by AST-node count, then stops at the first successful cost
layer. Optional observational pruning retains the cheapest representative
for an equal value vector, type and depth. Distinct expressions equivalent
on the examples may behave differently elsewhere; disable the pruning to
retain more alternatives. Only supplied examples are evaluated; no general
correctness is claimed. `expression_provider` renders replacements at a
frontend-supplied source span and still requires independent validation.

### Minimization and validation

`minimize_repair` first validates the starting proposal, then tries removing
one edit at a time and revalidates the remainder. It never uses an empty
patch or mutates the input. After each accepted deletion it restarts the
scan. A complete final scan with no Unknown result establishes minimality
under deletion of one edit from the retained nonempty subset, not global
minimality. Budget exhaustion preserves the last accepted subset and the
incomplete status. A changed proposal is marked MaybeIncorrect.

`diagnostic_regression_validator` compares diagnostic code/message
multiplicities before and after (ignoring moving source spans), rejects new
error/fatal identities, and requires a decrease in the trigger count.
It is intentionally a heuristic, not a compiler or equivalence proof.
`case_validator` runs caller-owned checks, fails on any Fail and returns
Unknown if any check is unresolved. A check suite cannot be empty.

### LibSynth bridge (optional C++20)

```cpp
#include <librepair/synth/SynthBridge.hpp>

auto select(const firestone::diag::SourceManager& source,
            const firestone::diag::Diagnostic& d,
            const std::vector<firestone::diag::RepairCandidate>& candidates,
            const firestone::diag::RepairEngine& validators) {
    return firestone::repair::select_with_libsynth(
        source, d, candidates, validators, {256, 128, 4096, 4096, 0});
}
```

Link `Firestone::repair_synth`. The bridge calls LibSynth's ProgramRepair
selector with concrete immutable candidate identities, validates edits and
requires all registered LibDiag validators to pass. It preserves LibSynth's
status, budget trace and bounded evidence, including interrupted searches
that retain a best accepted candidate. It never silently claims an
unverified candidate is accepted. The bridge does not replace LibSynth's
general SyGuS/SMT/component synthesis facilities.

## Budgets and safety

`SearchLimits` sets maximum results, admitted states, work, depth and cost.
Depth means token edit distance, selected groups, disabled constraints or
expression-tree depth depending on the algorithm. Expression cost means
AST nodes. Work is algorithm-specific iteration/DP/recognition accounting,
not a wall-clock guarantee. Opaque frontend printers, predicates, parsers,
solvers and validators are trusted code. They may perform more work than a
single counted callback and must have their own cancellation, process
isolation and resource budgets when running untrusted source. Coverage
ranking is linear in supplied coverage plus sorting; the other algorithms
are bounded. `Found` means solutions in the configured domain;
`Exhausted` does not prove no repair exists outside that domain.
`Limit` and `Unknown` explicitly preserve incomplete evidence.
Use direct algorithm reports when those details matter; the LibDiag
provider adapters return only candidate lists for its shared validator API.
All transactions and previews remain in memory. No filesystem mutation,
compiler invocation, test execution or network call is hidden inside a
repair algorithm.

## Tests

```sh
cmake -S firestone -B build-repair -DFIRESTONE_BUILD_TESTS=ON
cmake --build build-repair --target firestone_repair_test firestone_repair_synth_test
ctest --test-dir build-repair -R '^firestone\.(repair|repair_synth)$' --output-on-failure
```

The C++17 tests exercise typo repair, code-specific rules, actual LibLR
recognition and validation, LibRewrite, fault localization, constraint
unknown/limit handling, multi-file composition, minimization and expression
synthesis, including overflow rejection. The C++20 test verifies actual
LibSynth selection, bounded search and rejection of unverified candidates.
Both have installed-package consumer targets.
