# SMTLIB2

A C++17 header-only **foundation**, not a complete SMT-LIB implementation or a
production solver. Include `<smtlib2/smtlib2.hpp>` and link no library. The
headers and their bundled Firestone BigInt snapshot require only the C++
standard library; neither Libstone nor Satie is required by a consumer.
The syntax and protocol target [SMT-LIB 2.6](https://smt-lib.org/language.shtml),
specifically the 2024-09-20 release of the standard; the implementation
supports only the subset described below.
`CONFORMANCE.md` records the status of all 30 standard commands, the standard
options and info keywords, and every explicit deviation. Full SMT-LIB 2.6
conformance is **not** claimed. The solver covers bounded Boolean and `QF_BV`
fragments and a subset of `QF_LIA` conjunctions.

```cpp
#include <smtlib2/smtlib2.hpp>
#include <iostream>

int main() {
    smtlib2::Session session;
    for (const auto& r : session.execute(
        "(set-option :produce-models true) (declare-const p Bool) "
        "(assert (not p)) (check-sat) (get-model)"))
        std::cout << r.text << '\n';
}
```

## Optional SyGuS synthesis

Include `<smtlib2/sygus.hpp>` for a separate, one-shot subset of
[SyGuS 2.1](https://sygus-org.github.io/assets/pdf/SyGuS-IF_2.1.pdf):

```cpp
#include <smtlib2/sygus.hpp>
#include <iostream>

int main() {
    const auto answer = smtlib2::sygus::solve(R"(
        (set-logic LIA)
        (synth-fun target ((x Int)) Int
            ((N Int)) ((N Int (x 1 (+ N N)))))
        (constraint (= (target 2) 3))
        (constraint (= (target 7) 8))
        (check-synth)
    )");
    std::cout << smtlib2::sygus::render(answer) << '\n';
}
```

This returns `((define-fun target ((x Int)) Int (+ x 1)))`. The API accepts
one `synth-fun` with an explicit two-list grammar, earlier nonrecursive
helpers, and scalar terms in `BV`, `LIA`, or `NIA`. It supports ground
examples (including nonlinear integer examples and the historical LibSynth
BV65/BV2 definedness encodings) and exhaustively checks declared Bool/BV
variables up to `SearchLimits::max_universal_bits` (8 by default, hard cap 16).
It does not prove universally quantified Int constraints. Grammar templates
`(Constant S)` and `(Variable S)`, implicit grammars, multiple targets,
invariants, assumptions, and term binders are unsupported.

Search enumerates distinct terms by derivation height. A `solution` comes
from the grammar and has passed every replay. `infeasible` requires grammar
closure and a checked counterexample for every candidate; hitting a bound
instead returns `unknown`. Unsupported input returns `unsupported`, and
malformed or ill-sorted input throws a categorized `smtlib2::Error` with a
source span. The typed result retains a reason and search counters. This is
not a full SyGuS solver, does not run an external process, and does not add
SyGuS commands to `smtlib2::Session` or the C, Python, or Lua bindings.
See the [SyGuS test corpus](tests/sygus_corpus.md) for reproduction and limits.

## SMT-LIB reader and execution

The bounded S-expression reader validates SMT-LIB 2.6 token categories,
preserves token spelling and byte-based source locations, and normalizes
whitespace when printing. By default, strings, quoted symbols and comments
preserve non-ASCII bytes without validating or normalizing their encoding;
set `Limits::text_encoding = TextEncoding::utf8` to reject malformed UTF-8
scalar sequences there. Bare tokens remain ASCII-only, spans stay byte-based,
and no Unicode normalization is performed. The default parser is fail-fast: lexing
completes before parsing, the first error throws, and no partial tree is
returned. `parse_recover` is an opt-in concrete-S-expression reader that
returns the successfully parsed prefix with explicit `failed` nodes and several
categorized diagnostics, sorted by byte offset; a failed node is not valid
syntax and must not be executed. Callers must frame input themselves. `ErrorCategory`
distinguishes lexical, syntax, resource-limit, semantic and unsupported
errors, plus `unspecified` for legacy producers that have not been classified.
`parse_script` provides typed syntax separately from execution; its printer
uses retained source tokens, not edits to typed nodes. Use
`parse_script(source, limits, SyntaxMode::smtlib26)` to validate the pinned
script grammar, including predefined option value types and the forms
`p` and `(not p)` for propositional assumptions. It does not resolve names
or check sorts.

The implementation deliberately accepts four concrete-syntax extensions that
SMT-LIB 2.6 does not. In the Boolean fragment only, zero-argument
`and`/`or`/`xor`/`distinct` applications denote their fold's identity and
`(let () t)` is legal; the QF_BV tape keeps the standard arities and binding
grammar. The typed/command layer also accepts `(! term)` with no attributes and
bare `(push)`/`(pop)` defaulting to 1. They are recorded in `CONFORMANCE.md`
and covered by regression tests; they are not claims of standard conformance.
By default, and under `QF_UF`, execution is limited to Boolean terms.
A declared logic is validated against the sorts and operators it admits;
`LogicMode::require_explicit` makes `set-logic` mandatory instead of optional.
`Session(SyntaxMode::smtlib26)` enables both the strict grammar and explicit
logic selection.
`ALL` selects this solver’s combined Bool, linear Int and bounded bit-vector
signature (SMT-LIB 2.6 §4.2.1). A script can declare all three sorts, use
nonrecursive definitions, and query them in one model. Independent conjuncts
can use the integer and BV solvers; incompatible candidate interpretations or
unresolved mixed constraints yield `unknown`. A `sat` answer requires checking
every assertion and assumption against the same interpretation.
`define-sort` aliases can be nested and parameterized. For example, in
`QF_BV`, `(define-sort Byte () (_ BitVec 8))` makes `Byte` usable in
declarations, function signatures and result-sort qualifiers such as
`((as bvadd Byte) x #x01)`. In `QF_LIA`, an alias of `Int` can be used
where an integer constant is declared.
The Boolean solver translates `not`, `and`,
`or`, `xor`, `=>`, `=`, `distinct`, and `ite` to CNF and runs bounded,
deterministic DPLL. Core operators use the standard binary declarations and
their n>2 associative/chainable/pairwise sugar; the zero/one-argument
identity forms above are extensions. It validates SAT models independently, and returns
`unknown` when resource limits are exhausted. `ReferenceBoolSolver` retains
the exhaustive reference engine. `Session` reuses active assertion encodings
across Boolean checks and assertion-only scopes, and rebuilds lazily when
declarations change. Temporary assumptions do not persist. Each check starts
a fresh DPLL search. `BoolSolver::check_certified` optionally returns a
bounded, preorder propositional refutation together with the CNF it
certifies; the independent `check_unsat_certificate` checker validates that
supplied CNF, not its translation from source terms. An absent or
budget-exhausted certificate is not a proof and never turns an interrupted
search into `unsat`. `IncrementalBoolSolver::check_assumption_core` returns a
sufficient, not necessarily minimal, set of assumption indices after bounded
rechecks. `BooleanTheoryPlugin` is a documented DPLL(T) contract only; no
solver calls plugins, and learned clauses and theory propagation remain
unimplemented.

Use `(set-logic QF_BV)` to select the bounded bit-vector backend. For example,
`(declare-const x (_ BitVec 4)) (assert (= (bvadd x #b0001) #b0000))`
forces `x` to `#b1111`. The fragment covers `Bool` and 1–4096-bit sorts, the Core
connectives with their SMT-LIB arities and associativity, `ite`, and these
FixedSizeBitVectors operations: `bvnot`, `bvneg`, `bvand`, `bvor`, `bvxor`,
`bvnand`, `bvnor`, `bvxnor`, `bvadd`, `bvsub`, `bvmul`, `bvshl`, `bvlshr`, `bvashr`, `bvudiv`, `bvurem`,
`bvsdiv`, `bvsrem`, `bvsmod`, `bvcomp`, `concat`, the four unsigned and four
signed comparisons, and the indexed `extract`, `zero_extend`, `sign_extend`,
`repeat`, `rotate_left` and `rotate_right`. Constants may be written `#b…`,
`#x…` or `(_ bvN w)`. Strict sessions require a numeral `N` without leading
zeros that fits in `w` bits. Compatibility sessions and the standalone BV API
accept leading zeros and reduce `N` modulo `2^w`. `#b` and `#x` keep their exact
digit-count width, and a literal wider than 4096 bits through `Session` is an `unsupported` error rather than a
truncated value. Each term is given one definite sort: mixed operand sorts are
rejected, no operand width is coerced, and an extension past 4096 bits is an error
rather than a truncated value. Division and remainder at a zero divisor follow the
theory's definitions, and signed comparisons use the two's-complement order.
Simultaneous `let` binds strictly typed Bool/BV expressions with lexical
shadowing, and nonrecursive `define-fun` with `Bool` and 1–4096-bit BV parameters
is expanded into simultaneous lets. `bvcomp` requires equal-width BV operands
and returns a width-1 BV, not `Bool`. `bv2nat` and `(_ int2bv w)` remain
`unsupported`: they return or take `Int`, and the QF_BV tape admits only `Bool`
and `BitVec`. Quantifiers, recursion, the remaining indexed operators and every
other theory are unsupported. Use `get-model`, `get-value`, or the C++
`last_bv_result()` (machine-word backend) or `last_wide_bv_result()` (wide backend).

For at most 16 referenced bits, `bv_solver::check` uses exhaustive
enumeration; above that it bit-blasts the type-checked tape into shared CNF
and uses bounded, deterministic CDCL. Every SAT witness is replayed against
the original terms. `SatLimits` bounds structural work, generated gates, input
CNF variables and literals, and source depth; the separate `max_bits` cap bounds
referenced inputs. `Session` uses `max_variables` for that cap and switches to the
arbitrary-width backend for wide declarations or wide intermediate results.
Value/model replies with any width above 64 carry `WideBVValuesResponse` or
`WideBVModelResponse` with exact `Integer` values. Narrow replies retain the
original payload types. Exhausted construction or search yields `unknown`,
never `unsat`. `Session::last_unknown_diagnostic()` exposes a category, the
budget when the backend identifies it, and the reason used by
`get-info :reason-unknown`. A checked CNF refutation certifies the encoded
formula, not the soundness of source lowering. See [COMPLETE.md](COMPLETE.md)
for the checked-arithmetic regression and its limits.

The session supports Boolean declarations and nonrecursive definitions,
simultaneous `let`, scoped assertions, arbitrary Boolean assumption terms,
and model/value queries. It rejects unsupported commands or terms with an exception rather
than treating them as solved. For compatibility, the session allows an
omitted `set-logic`; model production is disabled by default, as the
2024-09-20 release requires. `check-sat-assuming` accepts arbitrary Boolean
terms, a deliberate superset of the standard's `symbol`/`(not symbol)`
propositional literals. Each response kind is gated by its own option:
`get-assertions` needs `:produce-assertions`, `get-unsat-assumptions` needs
`:produce-unsat-assumptions`, model and value queries need `:produce-models`,
and `get-assignment` is gated independently by `:produce-assignments`.
`:print-success` defaults to `false`; an enabling
`(set-option :print-success true)` emits its own `success`, commands with a
substantive response get no extra success, and `reset` restores `false`.
Mode:start options (`:produce-*`, `:global-declarations`,
`:interactive-mode`, `:random-seed`) must be set before `set-logic`, or before
the first check command in compatibility mode; `:verbosity`, the channel
options and `:print-success` can be set later. `:reproducible-resource-limit`
is unsupported: `get-option` reports the default `0` and `set-option` raises a
categorized error. `:global-declarations` keeps declarations across `pop` and
`reset-assertions`; without it, strict `reset-assertions` removes all local
declarations, including those at the first level. Compatibility mode retains
first-level declarations.

All seven standard info flags are answered. `:assertion-stack-levels` reports
the current push/pop depth; `:all-statistics` reports the number of assertions
after a current check; the implementation-specific `:smt-lib-version` and `:status`
answers are retained deliberately. Model queries are also available after
`unknown`; that interpretation is not a satisfying witness. Boolean
`get-model` renders user-declared constants on the wire and carries normalized
nonrecursive definitions separately in `ModelResponse`. `get-unsat-assumptions`
returns the empty list when the last unsatisfiable check had no assumptions.
Both `get-unsat-assumptions` and `get-unsat-core` are reduced by bounded
deletion rechecks; the result is sufficient and can be nonminimal.
`get-unsat-core` and `get-proof` require an empty assumption list.
`get-assignment`, `get-unsat-core` and `get-proof` are
supported under `:produce-assignments`, `:produce-unsat-cores` and
`:produce-proofs`. `:named` annotations in assertions,
nonrecursive definitions and compatible query arguments introduce scoped
nullary definitions. They require
closed, well-sorted terms and fresh names. A name from a popped local scope
may be reused. `get-assignment` reports only Bool labels; it works independently of
`:produce-models`, including after `unknown`. In `QF_LIA` and `ALL`, mixed
`get-value` / `get-model` replies use `ScalarValuesResponse` /
`ScalarModelResponse`: width -1 means Int, 0 means Bool, and positive widths
are bit-vectors. All-Int replies retain their original payload types.
`get-model` prints declared constants, excluding labels and `define-fun` names.
`get-proof` emits a solver-specific CNF refutation
that is independently checked before it is returned, for Boolean and QF_BV
`unsat`; `QF_LIA` has a separately checked finite-box enumeration certificate.
`:verbosity` and `:random-seed` accept numeral values and are reported by
`get-option`. `:interactive-mode` aliases `:produce-assertions`.
A standalone `Session` reports `:error-behavior` as
`continued-execution` (a caller catches the error and may issue another
command); the wire driver reports `continued-execution` under
`report_and_continue` and `immediate-exit` otherwise. Strict sessions allow
scripts to select append-mode files for both channels. For untrusted scripts
use `Session(SyntaxMode::smtlib26, FileOutputPolicy::streams_only)`; this
retains strict parsing and execution but declines file redirection. Compatibility
sessions use only the host streams unless explicitly enabled. `reset` restores
the destinations, not the host permission.

Input, nesting and delimited-text encoding limits are set via
`smtlib2::Limits`. Sessions own their state; mutating operations invalidate
the last result. Script execution is
sequential: successful earlier commands remain effective if a later command
fails. Quoted and unquoted spellings of the same symbol share an identity.
`ScriptBuilder` builds Boolean scripts and `run_protocol` executes commands
from a stream. By default the driver throws on errors. Pass
`ProtocolErrorPolicy::report_and_stop` or `report_and_continue` after the
input limits to emit SMT-LIB `(error "...")` responses. Unsupported features
emit `unsupported` and the stream continues. Continuation reports a rejected
command once and consumes its remaining bytes without buffering or executing
them. Quotes and comments still delimit text while discarding; an unclosed
frame runs to EOF. Input/output failures are transport exceptions.

Ordinary commands retain the 512-level recursive-tree ceiling. The default
session limits also admit up to 4096 levels for a flat, sort-checking reader
for strict QF_LIA assertions (Core/linear terms and an outer chain of
simultaneous `let`s). This path requires no user definitions or assertion
listing and does not expand terms. While such an assertion is active, checks
return `unknown` unless the other assertions and assumptions independently
prove `unsat`. Explicit lower input limits are honored.

Strict `QF_LIA` allows a product only of a numeral or negated numeral with a
visible declared `Int` constant, in either order. The check runs on the source
term, including inside definitions and queries, before any substitution. A `let`
binding or function parameter is not a free constant. Compatibility mode and
the solver-specific `ALL` still accept a literal coefficient times a compound
linear term.

Strict sessions check datatype declarations for signature errors and well-founded
constructors. A valid declaration receives `unsupported` because datatypes
cannot be installed in a `Session`.

Strict sessions check function definitions by sort before deciding whether
they can execute. This includes recursive calls, `:named` labels, declared
sort constructors and their aliases, and bit-vector widths beyond the solver's
execution limit. Inline labels must be closed and fresh; they cannot refer to
functions introduced by the enclosing recursive command. A declined command
leaves the previous result, assertions and visible names intact.

## Opt-in building blocks

These headers are additive building blocks; none of them adds a new SMT-LIB
command or integrates a new theory into `Session`.

- `<smtlib2/types.hpp>` (included by `elaboration.hpp`) provides
  `TypeEnvironment`: a per-instance arena of nominal sorts with explicit
  arity, exact function signatures, immutable typed application IDs, scoped
  shadowing, and rejection of handles from popped scopes, reset state,
  redeclarations or another arena. It now also supports overloaded/indexed
  Core operator resolution (`resolve`/`apply_core`), structural hash-consing
  of application IDs, and binder/quantifier-aware scoped handles
  (`push_binder`/`bind`/`pop_binder`). It remains a building block, not the
  session's declaration store, and is not wired into `elaboration.hpp`'s
  Boolean normalizer.
- `<smtlib2/certificate.hpp>` (included by `solver.hpp`) provides
  `UnsatCertificate` and the iterative `check_unsat_certificate` checker. It
  validates the caller-supplied CNF and handles hostile or malformed input
  safely; it does not certify a source-to-CNF translation.
- `<smtlib2/solver.hpp>` also exposes
  `solve_cnf_cdcl(clauses, variable_count, CnfCdclLimits)` for exact CNF:
  signed integers identify variables from 1 through `variable_count`, and zero
  is invalid. The result distinguishes `sat`, `unsat`, `resource_limit`, and
  `invalid`; SAT includes a total assignment replayed on the input. UNSAT
  supplies candidate RUP additions ending with the empty clause, which proof
  consumers must independently replay against their exact input. Work,
  variable count, original-plus-learned clause/literal counts, and decision
  depth have separate limits. Search state is not retained between calls.
- `<smtlib2/lia_solver.hpp>` is **not** part of the umbrella; include it
  explicitly. `ints.hpp` uses it on behalf of `Session`. `solve_lia` decides a conjunction of affine integer constraints
  over an explicitly bounded finite box using arbitrary-precision `Integer`
  arithmetic and no host floating point. `check_lia_model` and
  `check_lia_certificate` independently validate witnesses and enumeration
  proofs. It is complete for that box when its structural budget suffices,
  not for unbounded QF_LIA; integer bit complexity and allocations are not
  budgeted. `Session` reaches it only through `ints.hpp`, for the
  bounded conjunction fragment described there.
- `<smtlib2/bv_bitblast.hpp>` is an internal `bv_solver::detail` component
  included by `bv_solver.hpp`; it has no independent public entry point.
- `<smtlib2/logic.hpp>` defines the executable-fragment logic registry,
  `LogicCapabilities` and `LogicMode`, used by `Session` to enforce declared
  logics. It now also carries a metadata-only catalog of 53 standard SMT-LIB
  logics (`logic_catalog`/`find_catalog_logic`) and an honest `validate_logic`
  cross-check that reports, per logic, which features have a wired bounded
  fragment and which are `unsupported`/`unknown`. No logic is reported as
  fully decided. `set-logic` still gates on `find_logic`, so catalog-only
  names are never silently accepted.
- `<smtlib2/ints.hpp>` translates `QF_LIA` conjunctions into the finite-box
  `lia_solver` problem and is wired into `Session` through the documented
  DPLL(T) plugin boundary. It supports signed numeral coefficients on affine
  terms, pairwise integer disequalities, and negations that lower to a
  conjunction. It infers finite
  bounds from single-variable comparisons. When a coordinate is unbounded, it
  tries a candidate point and can return a validated `sat`; exhausting the
  guessed box is `unknown` unless inferred bounds contradict each other.
  In `QF_LIA` and `ALL`, `Session` additionally searches top-level `or`
  assertions for SAT witnesses by splitting them into conjunction branches.
  Every witness is checked against the original assertions. This is not a
  disjunctive UNSAT procedure: even if all branches are unsatisfiable, the
  fallback returns `unknown`. Nested disjunctions inside other operators are
  not split. The search generates at most `min(max_work, 64)` branch-tree
  nodes including the root, so there are at most 63 branch solves after the
  initial solve. `max_work` is per branch, **not an aggregate work budget**;
  each solve retains its existing backend limits and model checks. The pending
  branches contain up to 63 copies of the source term vector (with selected
  disjuncts substituted); the current branch, temporary copies and solver
  allocations add to this. There is no hard byte-memory cap: source size,
  arbitrary-precision integer size and allocations are not byte-budgeted.
  Embedders handling untrusted input must impose their own total time and memory
  limits.
- `<smtlib2/solver.hpp>` now additionally provides an additive `CDCLBoolSolver`
  (1-UIP learned clauses with explicit backjumping), a generic ordered
  `TheoryPluginRegistry` + DPLL(T) driver that can consult multiple
  `BooleanTheoryPlugin`s, and `BoolSolver::check_certified_ex` /
  `CDCLBoolSolver::check_certified` which improve refutation availability.
  Strict `Session` checks with proof production enabled keep a checked
  certificate before reporting `unsat` without assumptions; an exhausted
  proof search yields `unknown`.
- `<smtlib2/bv_solver.hpp>` / `<smtlib2/bv_bitblast.hpp>` now expose an
  additive arbitrary-width extended API (`check_arbitrary`, `width_arbitrary`,
  `value_arbitrary`, `literal_arbitrary`, `WideLimits`, default max width
  4096 bits) with width-generic multi-word bit-blasting. `Session` uses this path for wide terms. The
  legacy machine-word API and the ≤128-bit wide API are unchanged; above the configured
  limit is `unsupported`, budget exhaustion is `unknown`.

### The Firestone LibDSL-based DSL toolkit

`<smtlib2/dsl.hpp>` (included by the umbrella) provides a DSL construction
facility. Satie's `include/DSLtk.hpp` is the **source of truth** for the
feature set: seven composable CRTP mixins (`Pipeline`, `Operators`,
`PatternMatch`, `AST`, `Rewrite`, `ExprTemplates`, `CustomLiterals`) behind
`DSL<Derived, Features...>`. SMTLIB2 obtains those facilities from
`firestone/libdsl/LibDSL.hpp`, not from satie. Because the full C++20
`LibDSL.hpp` is **not bundleable** and consumers must remain C++17 and
hermetic, `amalgam8/extract_libdsl.py` produces a **reviewed, pinned-hash
C++17 extraction** (`include/smtlib2/generated_libdsl.hpp`) of just those
mixin ranges, in the distinct namespace `smtlib2::detail::firestone_dsl`, with
the bundled MIT notice. This is a reviewed extraction, **not a whole-LibDSL
bundle**; C++20-only facilities (class-type NTTP string tags, the full
magic_enum/parser/terminal/synthesizer subsystems) are omitted and documented
in the generator. The frontend's `OptParser`/`Directives` extraction
(`generated_frontend.hpp`) remains a separate, earlier profile.

`dsl.hpp` composes the seven mixins into `smtlib2::dsl::TermDSL` and
`smtlib2::dsl::Cost`, providing a concrete, tested capability: a tagged
S-expression term representation for Boolean SMT-LIB terms plus a terminating,
sound canonicalization rewrite system (double-negation elimination, `not` of a
Boolean constant, `and`/`or` identity and absorbing-element folding),
composable term predicates, pattern-based term classification, width-literal
parsing, a fused numeric cost expression, and readable rendering. It is a DSL
building block, **not** a solver: it does not change `Session`, `check-sat`,
any logic, or any theory procedure, and claims no conformance. Both
`generated_libdsl.hpp` and `generated_frontend.hpp` are reproducible through
the opt-in `smtlib2_regenerate_firestone` CMake target, which verifies them
against pinned source hashes. `tests/gen_libdsl.cpp` exercises the extraction
and `tests/dsl.cpp` the SMTLIB2 bridge.

### Standalone, opt-in theory decision procedures

The following headers are **not part of the umbrella** and are **not reachable
from `Session`** or `check-sat`. Include each explicitly; each is C++17
header-only, ODR-safe, deterministic, per-instance, uses exact `Integer`/
`Rational` (no host floating point), and pairs every `sat`/`unsat` answer with
an independent model/certificate checker. Each decides one **bounded, honestly
stated decidable fragment** and returns `unknown` (never a fabricated
`sat`/`unsat`) for anything outside it. They add no SMT-LIB command and do not
change the `check-sat` execution path.

| Header | Namespace | Fragment decided |
|---|---|---|
| `<smtlib2/reals.hpp>` | `smtlib2::lra` | `QF_LRA` conjunctions of linear Real constraints, exact Fourier–Motzkin with strictness, Farkas certificates |
| `<smtlib2/unbounded_lia.hpp>` | `smtlib2::ulira` | **unbounded** `QF_LIA` conjunctions, exact-rational Fourier–Motzkin inside branch-and-bound with a small-solution bound, Farkas branch-tree certificates |
| `<smtlib2/arrays.hpp>` | `smtlib2::arrays` | ground `QF_AX` with `select`/`store`, extensionality, read-over-write + congruence closure, independent refutation-tree checker |
| `<smtlib2/strings.hpp>` | `smtlib2::strings` | bounded word-equation/length fragment over a finite alphabet, exhaustive enumeration with exhaustion certificate |
| `<smtlib2/fp.hpp>` | `smtlib2::fp` | exact IEEE-754 binary16/32/64 value layer (integer-encoded, round-to-nearest-even) + bounded ground satisfiability |
| `<smtlib2/datatypes.hpp>` | `smtlib2::datatypes` | ground constructor/tester/selector theory over mutually recursive algebraic datatypes with injectivity/disjointness/occurs-check |
| `<smtlib2/quantifiers.hpp>` | `smtlib2::quant` | bounded sound ground instantiation — complete only over a finite fully-enumerated domain; incomplete instantiation is `unknown`, never `unsat` |

These are validated by `tests/reals.cpp`, `tests/lia.cpp`, `tests/arrays.cpp`,
`tests/strings.cpp`, `tests/fp.cpp`, `tests/datatypes.cpp`, and
`tests/quantifiers.cpp` respectively (plus `tests/cdcl.cpp`,
`tests/logic_validation.cpp`, `tests/types.cpp`, `tests/bv_wide.cpp` and
`tests/frontends.py` for the additive core work). They are **not** composed
into a DPLL(T) theory combination inside `Session`; that composition and full
SMT-LIB conformance remain open.

`SMTLIB2.xbind` describes the optional C ABI declared in
`<smtlib2/smtlib2_c.h>` and implemented by the single translation unit
`include/smtlib2/smtlib2_c.cpp`. C++ consumers never need it; a foreign
consumer compiles that one file and links it with the XBind-generated
bindings. The contract is validated against the repository's `lxbind`
schema. A Lua binding generated from this contract is checked into
`bindings/lua`; other emitters are not shipped. A **hand-written** (not
XBind-generated) Python `ctypes` wrapper over the same C ABI is in
`bindings/python`, with its own standard-library-only test.

## Compile the header as a CLI or REPL

From a directory containing a copied or installed `include/smtlib2` tree:

```sh
c++ -std=c++17 -DSMTLIB2_CLI  -x c++ include/smtlib2/smtlib2.hpp -o smtlib2-cli
c++ -std=c++17 -DSMTLIB2_REPL -x c++ include/smtlib2/smtlib2.hpp -o smtlib2-repl
printf '(assert false)(check-sat)\n' | ./smtlib2-cli     # unsat
./smtlib2-cli problem.smt2
./smtlib2-repl
```

The CLI reads one file, `-`, or stdin and streams responses to stdout. It
stops on the first SMT error (wire error on stdout, exit 1). Both tools
support `--strict` for SMT-LIB 2.6 script syntax, mandatory logic selection,
and file output channels. Both support `-h`/`--help`. Invalid arguments
produce a diagnostic and exit 2.
The REPL keeps one session, accepts multiline commands and multiple commands
per line, and prompts on stderr (`--no-prompt` disables this). Type `:help`
or `:quit` between commands; `(exit)` and clean EOF also end the session.
SMT errors permit another REPL command after the rejected input ends. The REPL uses ordinary stream input, without
terminal editing or history.

Select exactly one flag in exactly one translation unit for an executable.
Defining both is a compile error. Leave both undefined to use the library
with your own `main`, including in multiple translation units.

## Build and install

```sh
cmake -S headstone -B build/headstone -DCMAKE_BUILD_TYPE=Debug
cmake --build build/headstone
ctest --test-dir build/headstone --output-on-failure
cmake --install build/headstone --prefix /chosen/prefix
```

`cmake -S headstone/SMTLIB2 ...` also works. Consumers may use
`find_package(SMTLIB2 CONFIG REQUIRED)` and `Headstone::SMTLIB2`, or copy the
`include/smtlib2` directory. The example is `examples/boolean.cpp`. The CTest
suite has 28 tests: the original 14 (including `smtlib2_c_abi_tests` for the
optional C ABI and `smtlib2_installed_frontends` for a clean install and a
C11 compile of `smtlib2_c.h`), a `smtlib2_python_binding` test, eleven
standalone theory/core suites (`reals`, `lia`, `arrays`, `strings`, `fp`,
`datatypes`, `quantifiers`, `cdcl`, `logic_validation`, `types`, `bv_wide`),
and two LibDSL suites (`gen_libdsl`, `dsl`). Standalone suites build only when
their test source is present.

To fuzz the lexer, parser, typed-syntax printer and a bounded command executor
with Clang, run from `headstone/SMTLIB2`:

```sh
clang++ -std=c++17 -g -O1 -fsanitize=fuzzer,address,undefined \
  -Iinclude tests/fuzz_parser.cpp -o fuzz_parser
./fuzz_parser -runs=50000
```

Seeding a corpus with small valid scripts reaches the executor: every command
must either succeed or raise an ordinary exception, and replaying the same
input must produce identical responses.

## Amalgam8 and Firestone

`amalgam8/Firestone.am8` selects Firestone's arbitrary-precision `BigInt`.
`cornerstone/Amalgam8` bundles it into the checked-in
`include/smtlib2/generated_firestone.hpp`, retaining its license notice.
`smtlib2::Integer` exposes this type. Exact integer and rational value utilities
include numeral and decimal parsing, Euclidean division, and rational
arithmetic. `lia_solver.hpp` builds a standalone, explicitly bounded LIA
decision procedure on these values. `Session` reaches it through `ints.hpp`
for integer conjunctions in `QF_LIA` and `ALL`; the generic
`TheoryCapabilities` flags remain false.
`smtlib2::BitVector` provides exact fixed-width value operations for arbitrary
widths, including SMT-LIB signed and unsigned division and remainder. It is a
concrete value layer, not a term representation or a solver, and the tests
cross-check the `QF_BV` fragment's arithmetic against it.
Amalgam8 itself uses Firestone's LibDSL while generating the header. The
regeneration is a development-time operation; consumers need neither.

The opt-in executable modes additionally use a private C++17 profile of
LibDSL's native-schema `cli::OptParser` (both modes) and
`repl::Directives` (REPL directive tokenization, binding, and dispatch).
Amalgam8's catalog lists the full C++20 `LibDSL.hpp` as **not bundleable**.
`amalgam8/extract_frontend.py` instead extracts reviewed source ranges,
verifies source and MIT license hashes, and emits `generated_frontend.hpp`.
Its adaptations use C++17 lookup/prefix operations, plain schema descriptions
for help, and printable ASCII for user text in argument diagnostics.
It includes no third-party Unicode tables, terminal backend, or script runner.
The generated types live outside Firestone's public namespaces.

To verify the snapshot against a local Libstone tree:

```sh
cmake -S cornerstone/Amalgam8 -B build/amalgam8 -DAMALGAM8_BUILD_TOOLS=ON
cmake --build build/amalgam8 --target amalgam8
cmake -S headstone -B build/headstone \
  -DSMTLIB2_AMALGAM8_EXECUTABLE="$PWD/build/amalgam8/amalgam8"
cmake --build build/headstone --target smtlib2_regenerate_firestone
```

The target compares both generated headers against the checked-in snapshots; it does
not rewrite source files. See `CONFORMANCE.md` for the command-by-command status,
`AGENTS.md` for the implementation plan, and the `@implstring` comments for the
per-header contracts.
