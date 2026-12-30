# SMT-LIB 2.6 conformance status

**This document does not claim conformance.** It records, command by command,
what this component implements against the SMT-LIB 2.6 script/command language,
what it explicitly rejects, and what remains to reach conformance. The
normative reference used for this audit is SMT-LIB 2.6, release 2024-09-20
(`smt-lib-reference-v2.6-r2024-09-20.pdf`), obtained through `proxychains`
because the direct HTTPS path was unavailable. That release changed the
`:print-success` default from `true` to `false` and removed the standard default
for `:verbosity`; the 2021-05-12 release must not be used for those two values.
The command inventory is the 30 standard commands enumerated in
`include/smtlib2/lexer.hpp` (`detail::commands`); the option and info-flag
inventories are those of §3.9 and §4.1 of the standard. Where the standard
leaves a choice to the solver, the choice made here is stated below rather than
hidden.

The standard permits `unsupported` for unimplemented inputs and `unknown` for
inconclusive checks. Syntax and protocol conformance are therefore distinct
from supported-logic coverage and decision completeness. `Session` reaches
bounded Boolean and bit-vector fragments, a subset of integer
arithmetic and their solver-specific scalar `ALL` profile. Separate, opt-in, independently-checked decision procedures for
Reals, unbounded LIA, arrays, strings, FP, datatypes and quantifiers now exist
as standalone headers (§6, §7), but they are not composed into `check-sat`, so
end-to-end theory coverage and decision completeness remain limited.

§6 records which deviations have been closed since this matrix was first
published and which remain open.

The optional [`smtlib2::sygus::solve`](README.md#optional-sygus-synthesis)
entry point implements a bounded subset of SyGuS 2.1 as a separate protocol.
It does not extend SMT-LIB `Session`, change the matrix below, or imply
full SyGuS conformance.

## 1. Command matrix

Legend: **S** = executed with the stated preconditions; **P** = parsed into
typed syntax but not executed (categorized `unsupported` error); **U** =
rejected with a categorized `unsupported` error.

| # | Command | Status | Preconditions / response |
|---|---|---|---|
| 1 | `assert` | S | Any supported term of sort Bool. `:named` annotations are peeled for execution, retained by `get-assertions`, and drive `get-assignment`/`get-unsat-core`. |
| 2 | `check-sat` | S | Returns `sat`, `unsat` or `unknown`; `sat` carries a validated model. |
| 3 | `check-sat-assuming` | S / D | In compatibility mode only: arbitrary Boolean terms, including compound formulas and `QF_BV` comparisons. This is a deliberate superset of the standard's `⟨prop_literal⟩*` grammar (`symbol` or `(not symbol)`), recorded as deviation D14. |
| 4 | `declare-const` | S | `Bool`, `(_ BitVec n)` with `1 ≤ n ≤ 4096` under `QF_BV`, `Bool`/`Int` under `QF_LIA`, or all three under `ALL`. |
| 5 | `declare-datatype` | U | Strict mode checks constructor and selector signatures and well-foundedness before declining execution. |
| 6 | `declare-datatypes` | U | Same checks across the whole mutually recursive group, including arities and nested sort references. |
| 7 | `declare-fun` | S / U | Nullary functions only; non-nullary signatures are rejected. |
| 8 | `declare-sort` | S / U | Nominal sorts in the Boolean fragment and `ALL`; no solver for terms of the resulting uninterpreted sorts. |
| 9 | `define-fun` | S / U | Nonrecursive definitions with sort-checked parameters: all-Bool fragment, plus `Bool` and 1–4096-bit `(_ BitVec n)` parameters under `QF_BV`. QF_BV calls expand into simultaneous `let`s. QF_LIA and ALL support sorted nonrecursive definitions; BV recursion and widths above 4096 are unsupported. |
| 10 | `define-fun-rec` | S / U | One active Boolean definition. If bounded unfolding cannot establish a total interpretation, the check is inconclusive. |
| 11 | `define-funs-rec` | U | Strict mode validates signatures, bodies and inline labels over the selected signature before declining execution. |
| 12 | `define-sort` | S / U | Scoped, parameterized aliases of supported sorts in the Boolean, `QF_BV` and `QF_LIA` fragments. |
| 13 | `echo` | S | Returns the string literal with doubled quotes. |
| 14 | `exit` | S | Resets all state and marks the session exited; later commands are errors. |
| 15 | `get-assertions` | S | Requires `:produce-assertions`. |
| 16 | `get-assignment` | S / U | Requires `:produce-assignments` and sat mode (a current `sat` or `unknown`); `:produce-models` is independent. Reports every visible closed Bool label in the supported fragments, including `QF_LIA`. |
| 17 | `get-info` | S | All seven standard info flags are answered, including `:assertion-stack-levels`; the implementation-specific `:smt-lib-version` and `:status` answers are also retained. Unknown keywords give an `unsupported` error. |
| 18 | `get-model` | S / U | Requires `:produce-models` and sat mode. Prints interpretations of user-declared constants as `define-fun` forms. An interpretation after `unknown` need not satisfy the assertions. |
| 19 | `get-option` | S | Thirteen recognized predefined options; `:reproducible-resource-limit` reports its standard default `0` but cannot be set; unknown options give an `unsupported` error. |
| 20 | `get-proof` | S / U | Requires `:produce-proofs` and a current `unsat` with no assumptions. The Boolean and QF_BV CNF refutations and `QF_LIA` enumeration certificates have independent checkers. |
| 21 | `get-unsat-assumptions` | S | Requires `:produce-unsat-assumptions` and a current `unsat`. The set is reduced by bounded deletion rechecks; an ordinary `check-sat` has the empty assumption set. |
| 22 | `get-unsat-core` | S | Requires `:produce-unsat-cores` and a current `unsat` with no assumptions. The named core is reduced by bounded deletion rechecks. |
| 23 | `get-value` | S / U | Requires `:produce-models` and sat mode. |
| 24 | `pop` | S | Bounded to 1025 scopes; excess is a resource-limit error. The standard grammar requires a numeral; bare `(pop)` is a documented extension defaulting to 1. |
| 25 | `push` | S | Bounded to 1025 scopes. Bare `(push)` is the same extension. |
| 26 | `reset` | S | Clears options, declarations, assertions, assumptions, results and the declared logic. |
| 27 | `reset-assertions` | S | Strict mode keeps options and global declarations and clears the entire local context. Compatibility mode also retains first-level declarations. |
| 28 | `set-info` | S | Checks values for `:smt-lib-version` and `:status`; other metadata attributes may be valueless and do not affect inference. |
| 29 | `set-logic` | S / U | Accepts `QF_UF`, `QF_BV`, `QF_LIA` and the solver-specific Bool/Int/BV `ALL`; other logics give an `unsupported` error. A second `set-logic` before a full `reset` is a semantic error. Strict frontends require logic selection before context commands — see D2. |
| 30 | `set-option` | S / U | Thirteen recognized predefined options; `:reproducible-resource-limit` and other options give an `unsupported` error. Mode:start options are restricted as described in §2. |

All 30 commands are parsed into typed syntax by `parse_script`.
`SyntaxMode::smtlib26` checks the pinned script grammar, including predefined
option shapes, and rejects the concrete syntax extensions in D14 and D15.
The default syntax mode continues to accept those extensions. Executed commands
are validated before any state changes; a failed command leaves the current
context and last result intact.

## 2. Options

| Option | Status | Default | Effect |
|---|---|---|---|
| `:print-success` | S | `false` | Standard default in the 2024-09-20 release. May be set at any point; the enabling `set-option` itself emits `success`, commands with their own response get no extra success, disabling emits none, and `reset` restores `false`. |
| `:produce-models` | S | `false` | Gates `get-model`/`get-value`; the standard default. |
| `:produce-assertions` | S | `false` | Gates `get-assertions`. |
| `:produce-unsat-assumptions` | S | `false` | Gates `get-unsat-assumptions`. |
| `:produce-assignments` | S | `false` | Gates `get-assignment`. |
| `:produce-unsat-cores` | S | `false` | Gates `get-unsat-core`. |
| `:produce-proofs` | S | `false` | Gates `get-proof`. |
| `:global-declarations` | S | `false` | Keeps declarations across `pop` and `reset-assertions`. |
| `:interactive-mode` | S | `false` | Deprecated alias for `:produce-assertions`. |
| `:verbosity` | S | `0` | Numeral; `0` is an implementation choice because the 2024 release has no standard default. Recorded and reported by `get-option`; may be set at any point. |
| `:random-seed` | S | `0` | Numeral; start-mode only. Recorded and reported by `get-option`. |
| `:reproducible-resource-limit` | U | `0` | Standard optional option. `get-option` reports the default `0`; `set-option` is a categorized `unsupported` error because the resource-limit semantics are not implemented. |
| `:diagnostic-output-channel` | S / U | `"stderr"` | Selects an append-mode file in the strict profile. The restricted streams-only embedding permits only the default. |
| `:regular-output-channel` | S / U | `"stdout"` | As above, for responses and wire errors. The new destination receives the response to the command setting it. |

The mode:start options (`:produce-*`, `:global-declarations`,
`:interactive-mode`, `:random-seed`) may be set only in start mode. Start mode
ends at `set-logic`, or in compatibility mode at the first check command;
`:global-declarations` must additionally precede declarations. `:verbosity`,
the channel options and `:print-success` may be set later. `:verbosity`,
`:random-seed` and `:reproducible-resource-limit` accept only numerals. File
routing is enabled by strict syntax by default, including in C++. Full `reset`
restores default destinations. `FileOutputPolicy::streams_only` explicitly
selects a restricted embedding with no script-selected files; this is also the
compatibility default. It is not the full required option interface.

## 3. Info keywords

| Keyword | Response |
|---|---|
| `:name` | `"SMTLIB2"` |
| `:version` | `"0.1.0"` |
| `:authors` | `"Libstone"` |
| `:error-behavior` | `continued-execution` from a standalone `Session` and the wire driver's `report_and_continue` policy; `immediate-exit` from the driver's other policies. Continuation discards the offending input to its lexical boundary; actual I/O failures propagate. |
| `:assertion-stack-levels` | Numeral equal to the number of levels besides the first assertion level. |
| `:smt-lib-version` | `2.6` — implementation-specific keyword answer, retained deliberately. |
| `:status` | The value set by `set-info :status`; a semantic error if unset. Implementation-specific keyword answer. |
| `:reason-unknown` | Requires a current `unknown` result; otherwise a semantic error. Uses the same reason as the C++ `Session::last_unknown_diagnostic()`. |
| `:all-statistics` | `(:assertion-count n)` after a current check, including `unknown` (sat mode). |

The seven standard flags are all recognized; `:smt-lib-version` and `:status`
are two additional, deliberately retained implementation answers. An
unrecognized keyword produces a categorized `unsupported` error.

## 4. Terms, sorts and theories

| Area | Status |
|---|---|
| Core Boolean connectives (`not`, `and`, `or`, `xor`, `=>`, `=`, `distinct`, `ite`, `true`, `false`) | S with binary declarations and the standard n>2 associative/chainable/pairwise sugar; `=>` is right-associative. Zero/one-argument `and`/`or`/`xor`/`distinct` are documented identity extensions in the Boolean fragment only — D15. |
| Simultaneous `let`, lexical shadowing, nonrecursive Boolean `define-fun` | S in the Boolean fragment. An empty binding list is a documented extension there only — D15; the QF_BV tape keeps the standard one-or-more binding grammar. |
| Simultaneous `let` and nonrecursive Bool/BV `define-fun` | S in `QF_BV`; also supported over QF_LIA and ALL scalar sorts. |
| Result-sort qualifiers `(as identifier sort)` | S in `QF_BV` for supported identifiers (including indexed identifiers), constants and function applications; execution checks the actual result sort. |
| `match`, `par`, quantifiers, mutually recursive definitions | Parsed into typed syntax; execution is unsupported. |
| `Bool` and 1–4096-bit `(_ BitVec n)` sorts through `Session` | S. Strict single-sort operand typing; strict decimal literals must fit their width. Compatibility mode retains reduction modulo `2^w`. `#b`/`#x` retain exact digit-count width. |
| `Int` with `+`, `-`, signed numeral multiplication, `<=`, `<`, `>=`, `>`, `=`, `distinct` and integer literals under `QF_LIA` | S for conjunctions (including after lowering negation) whose finite bounds are derivable from single-variable comparisons. Unbounded dimensions can produce a validated SAT witness but exhaustion of a guessed box is inconclusive unless the inferred bounds contradict each other. |
| Top-level disjunctions in `QF_LIA` and `ALL` | Bounded witness-only branch search; source assertions are replayed before `sat`. All-unsat branches yield `unknown`, as do nested unsupported combinations and branch-budget exhaustion. See `README.md` for limits. |
| `declare-sort`, `define-sort`, one active `define-fun-rec` with bounded unfolding | S in the Boolean fragment. |
| Reals, Arrays, FP, Strings, datatype theory, UF with arguments, quantifiers, unbounded `QF_LIA`, logics other than `QF_UF`/`QF_BV`/`QF_LIA`/`ALL` | U. |
| `QF_BV` operations | See `README.md`. `bvcomp` is supported with equal-width BV operands and a width-1 BV result; `bv2nat` and `(_ int2bv w)` remain unsupported because they cross into `Int`. Bit-blasting above 16 referenced bits is reachable from `Session` up to the referenced-bit and work budgets. |

## 5. Responses

`check-sat` returns `sat`/`unsat`/`unknown`. `get-model` returns a parenthesized
sequence of `(define-fun ...)` forms. `get-value`, `get-assignment`,
`get-assertions`, `get-unsat-assumptions` and `get-unsat-core` return
parenthesized sequences. `get-info` returns `(:keyword value)`, `get-option`
returns `true`/`false` for Boolean options and a numeral for typed options, and
`echo` returns the string literal. `get-proof` returns a solver-specific
`(proof (cnf-refutation ...))` term whose clauses and preorder tree can be
reconstructed and validated independently with
`smtlib2::check_unsat_certificate`; no proof is fabricated when certificate
generation is exhausted or the certificate fails its own check.

Unsat assumption and core sets are reduced by bounded deletion rechecks (at
most 64 per query). Inconclusive or exhausted rechecks leave a sufficient,
possibly nonminimal set.

Errors are `smtlib2::Error` values with an `ErrorCategory` (`lexical`, `syntax`,
`resource_limit`, `semantic`, `unsupported`, or legacy `unspecified`). The CLI,
the wire driver render unsupported features as `unsupported` and execution
errors as `(error "...")` under their wire policies. The optional C ABI
exposes a borrowed diagnostic; direct `Session::execute` throws — see D9.

## 6. Deviation ledger

### Closed in this revision

- **D5/D6 — non-minimal unsat assumptions/cores.** Minimality is optional.
  Bounded deletion rechecks return a sufficient subset; `check-sat` now
  also permits an empty assumption response.
- **D10 — `Session` QF_BV 16-bit cap.** Closed: `max_variables` bounds referenced bits, so script-level checks reach the bit-blasted backend. The
  C++ `bv_solver::check` cap remains caller-controlled.
- **D11 — `:produce-models` default.** Closed: it defaults to the standard
  `false`.
- **D12 — `:error-behavior`.** Closed: a standalone `Session` and the wire
  continuation policy report `continued-execution`; other wire policies report
  `immediate-exit`.
- **D13 — typed options and file output channels.** The standard channel
  options route to files in strict sessions, or by host opt-in in compatibility mode.
  `:verbosity`, `:random-seed` and the production options are validated and
  reported. The optional `:reproducible-resource-limit` remains unsupported.
- **xbind — no contract, no bindings.** Closed at the contract level: a real C
  ABI (`smtlib2_c.h` plus the single implementation TU `smtlib2_c.cpp`) and a
  schema-validated `SMTLIB2.xbind` exist. A generated Lua binding is checked
  into `bindings/lua`. XBind still has no Python emitter, so no *generated*
  Python binding is shipped; a hand-written `ctypes` Python wrapper over the
  same C ABI (with its own test) is now in `bindings/python`.
- **Four-worker pass — command/option/BV defects.** `:assertion-stack-levels`
  is implemented; a second `set-logic` has an accurate semantic diagnostic;
  `get-assignment` no longer requires `:produce-models`; mode:start options are
  gated by start mode; `reset-assertions` retains first-level declarations in compatibility mode;
  `define-fun` works under `QF_BV`; `bvcomp` and decimal-literal modulo
  semantics are implemented; BV fragment errors are categorized; and
  `:reproducible-resource-limit` reports its default without pretending to
  implement it. Each has a regression test in §7.

### Still open and documented deviations

- **D1 — No general theory solving *inside `Session`*.** `Session` still
  reaches only bounded Boolean, `QF_BV` and a finite-box `QF_LIA` conjunction
  fragment. However, standalone, opt-in, independently-checked decision
  procedures now exist for Reals (`QF_LRA`), unbounded `QF_LIA`, arrays
  (`QF_AX`), strings (bounded), FP (bounded ground), datatypes (mutually
  recursive) and quantifiers (finite-domain instantiation). They are NOT wired
  into `check-sat` and NOT composed into a DPLL(T) combination, so the
  end-to-end solver gap remains open: uninterpreted functions with arguments,
  theory combination, and a complete procedure for every standard logic are
  still unimplemented. Full SMT-LIB 2.6 conformance is still not claimed.
- **D2 — logic validation is partial.** `QF_UF`, `QF_BV`, `QF_LIA` and `ALL`
  are registered and enforced against the implemented fragments, and
  `LogicMode::require_explicit` makes `set-logic` mandatory. `logic.hpp` now
  adds a metadata catalog of 53 standard logics and an honest `validate_logic`
  that reports, per logic, which features have a wired bounded fragment and
  which are `unsupported`/`unknown`; no logic is reported fully decided.
  `set-logic` still gates on `find_logic`, so catalog-only names are never
  silently accepted. `ALL` advertises the combined executable scalar signature.
- **D4 — recursive definitions and sorts are partial.** One active
  `define-fun-rec` with bounded unfolding, `declare-sort` and `define-sort` are
  supported for the Boolean fragment. `define-sort` is also executable in
  `QF_BV` and `QF_LIA` for their supported sorts. A standalone `datatypes.hpp` now decides
  a ground constructor/tester/selector theory over mutually recursive
  algebraic datatypes (injectivity, disjointness, occurs-check), but it is not
  reachable from `Session`. BV values execute, but fresh uninterpreted sorts under `QF_BV` do not.
- **D7 — proof availability.** Strict mode precomputes the requested proof
  before reporting `unsat` after an assumption-free check. Failure to produce
  a checked certificate yields `unknown`. Compatibility mode still attempts
  proof generation on demand and can report `unsupported`. The typed CNF
  proof payload exposes the clauses and certificate for independent replay;
  the checker does not verify lowering from source constraints.
- **D8 — `unknown`** is distinct from errors. Exhausted budgets, unsupported
  combinations and incomplete proof searches never become `unsat`. This is a
  guarantee, not an open gap.
- **D9 — the default parser is fail-fast.** `parse_recover` is an opt-in
  concrete-S-expression reader that returns a prefix with explicit `failed`
  nodes and several categorized diagnostics; it does not recover typed command
  grammar, and a failed node must never be executed or round-tripped. The C++
  API still throws on errors while wire rendering belongs to `run_protocol`, the
  CLI and the C ABI.
- **D14 — `check-sat-assuming` is a deliberate superset.** The standard's
  grammar admits only `symbol` or `(not symbol)` propositional literals; this
  compatible parser and executor accept arbitrary Boolean terms, including
  compound formulas and `QF_BV` comparisons. The strict syntax mode only
  permits propositional-literal shapes; resolving the symbol's sort and
  declaration belongs to execution.
- **D15 — four concrete-syntax extensions.** The Boolean fragment accepts
  zero-argument applications of `and`/`or`/`xor`/`distinct` as identity forms
  and an empty `let` binding list; the QF_BV tape deliberately keeps the
  standard arities there and rejects these forms. The typed/command layer also
  accepts a zero-attribute `(! term)` annotation and bare `(push)`/`(pop)`
  defaulting to 1. SMT-LIB 2.6 requires one argument, one binding, one
  attribute and one numeral respectively. The strict syntax mode rejects all
  four forms; semantic operator arity checking belongs to execution.
- **D16 — valueless attributes.** The parser accepts bare keywords where the
  grammar permits them. Known `set-info` attributes that require a value
  still reject an omitted value, and unknown options are unsupported.
- **D17 — `:named` inline definitions are partial.** SMT-LIB 2.6 allows a
  `:named` annotation on any closed subterm in a command argument and defines
  it as a fresh nullary function symbol. The executable scalar fragments expand
  them in assertions, nonrecursive definitions and compatible query arguments
  with scope, closure and freshness checks, including under `QF_LIA`.
  Recursive bodies are validated in strict mode, including their inline
  labels. Execution of recursive commands with inline labels is unsupported.
- **D19 — width caps, composition and bindings.** `Session` supports widths
  1–4096 including intermediate results and exact model queries. The direct
  `check_arbitrary` API exposes configurable width and work limits. The BV
  backend uses shared CNF and bounded CDCL with explicit gate, CNF, and depth
  limits; the frozen LibSynth corpus is decisive under its documented budget. Standalone
  procedures for Reals/arrays/datatypes/FP/strings/quantifiers now exist but
  are not composed into `check-sat`. XBind still has no emitter for targets
  other than Lua; a hand-written (not generated) Python `ctypes` binding is
  shipped. Complete per-logic decision procedures, multi-theory DPLL(T)
  composition, and script-level reachability of these fragments remain open.

## 7. Verification evidence

### Scalar disjunction witness search

`tests/session_incremental.cpp` covers two intersecting disjunctions, model
queries, push/pop, all-unsat branches returning `unknown`, a nested unsupported
combination, an `ALL` mixed Bool/Int witness, ill-sorted branch rejection and
the 64-node cap. This fallback does not produce a combined proof or change the
completeness claim for `QF_LIA` or `ALL`. GCC C++17 runs passed for
`session`, `session_incremental`, `session_bitvector`, and `protocol`;
`session_incremental` also passed Clang ASan/UBSan. The work limit is per
branch, not global; source-copy memory is not bounded in bytes.

### Wire recovery, file routing and deep assertions (2024-09-20 profile)

Sections 4.1.2 and 4.1.8: `continued-execution` preserves the state before
the offending command. The wire driver emits and flushes **one** error at the
failure, discards the rest of that frame using constant space, and resumes at
the next lexical boundary. Parentheses in strings, quoted symbols and comments
are not boundaries. Incomplete input extends to EOF; there is no attempt to
execute plausible command text inside it. The CLI still stops immediately on
errors. Neither stream I/O failure nor EOF is a subsequent SMT command.

Section 4.1.7: both required output channels support file creation and append
in strict CLI, REPL and C++ sessions. The default destinations remain the
host streams. The opt-out for embedding is `FileOutputPolicy::streams_only`.

The 25-file QF_LIA sample below now completes with **25 `unknown`, zero
errors**. The previously rejected assertion depths were 963 and 2233 (twice).
The 4096-level flat reader checks operator ranks, identifier visibility and
simultaneous binding sorts iteratively. It records an inconclusive assertion
on the current frame; `pop`, `reset-assertions` and `reset` discard it at the
usual points. It does not construct a recursive tree, solve the assertion,
or pretend it was true. The byte/token limits, explicit caller depth limits,
and the ordinary recursive path's depth cap remain in force.

Validation: full Clang CTest (28/28), `tests/session.cpp` and `tests/protocol.cpp`
under ASan/UBSan, and `tests/reference_corpus.py` on the QF_LIA sample with a
512 KiB process stack. Regressions cover a 100,000-level rejected frame,
embedded fake commands and a 200,000-byte quoted tail, state after rejection,
2200 nested lets, malformed deep terms, and caller-imposed limits. The Z3
profile and sort comparisons still match 240 and 207 replies respectively;
the 300-file BV corpus still returns 151 `unsat` and 149 `unknown`.

### Strict declaration and product validation

- **SMT-LIB 2.6 §4.2.3:** strict datatype validation checks fresh sort and
  function names, parametric arities, sort parameters, field sorts, the
  restriction on nested references to group members, and inductive
  well-foundedness. A cycle without a finite constructor path is an error;
  a productive group reaches `unsupported` without changing the session.
- **Pinned [`QF_LIA` catalog](https://github.com/SMT-LIB/smt-lib.github.io/blob/bd13865207f2d4c26eef25974f9cba5f0502fcd7/Logics/QF_LIA.smt2):**
  strict product validation runs over the typed source AST, with the current
  signature and lexical scopes, before elaboration. The iterative deep
  reader uses the same operand rule. Both reject compound operands, bound
  variables, defined aliases and products of two numerals. Compatibility
  execution and the solver-specific `ALL` retain affine coefficients over
  compound expressions.
- **Pinned `QF_BV` catalog and §3.5:** strict decimal literals reject extra
  leading zeros and values outside the declared width. The eight 2.7 overflow
  predicates are absent from the pinned 2.6 signature and their names are
  available for user declarations. The indexed sort `(_ BitVec n)` does not
  prevent a declaration of the separate simple sort `BitVec`.
- **Other declaration errors:** redeclarations, unknown indexed sorts and
  invalid recursive signatures are checked before the unsupported reply.
  Recursive bodies are sort-checked against the entire command-local recursive
  signature, including call arguments and result sorts.

Validation covers wire replies and state preservation, typed-AST and text
product checks, and products under 2,200 nested `let`s. A generated 120-group
datatype check matched an independent fixed-point oracle (51 productive and
69 ill-founded groups). The pinned 300-file BV corpus retained 151 `unsat`
and 149 `unknown`; all 25 pinned QF_LIA scripts still reached `check-sat` and
returned `unknown` with a 512 KiB process stack. Neither corpus produced errors.

### Recursive body and inline-definition validation

Sections 4.1.6 and 4.2.3: strict sessions check `:named` values, closure,
freshness, and visibility in left-to-right postorder across all recursive
bodies. A label's defining term does not see functions introduced by the
enclosing recursive command. The bodies see earlier inline labels and the
whole recursive signature. For example, `(define-fun-rec f () Int (! true
:named label))` in strict `ALL` reports the result-sort error. Valid scalar
recursive commands with inline labels receive `unsupported`; neither reply
changes the prior result, assertion stack or signature.

The audit also checks scalar quantified bodies and integer operator ranks
in unsupported `ALL` recursive commands, rejects `match` in strict sessions
whose signature has no datatypes, and validates calls to an existing Boolean
recursive function by rank without unfolding it.

The same typed-AST validator now handles nominal sorts and applications of
declared sort constructors. Sort equality uses normalized constructor
applications after alias substitution, so `(Box U)` and `(Box V)` differ
even when both are non-executable. In strict `ALL`, after `(declare-sort U 0)`,
`(define-fun-rec f () U true)` now reports a result-sort error. A well-sorted
definition using `U` still receives `unsupported` without installing a name.
`define-fun` uses the same validation before trying to execute its body.

Bit-vector ranks use exact natural-number widths and indices. A strict sort
alias can denote a legal width larger than the solver's execution limit, and
unused alias arguments do not impose that limit on the resulting sort. The
4096-bit execution cap remains. Sort expansion is independently bounded at
128 levels and 4096 nodes. Strict wire regressions cover distinct and nested
nominal applications, equivalent aliases, scope removal, mutual calls,
qualifiers, quantification over nominal sorts in `ALL`, and BV widths and
indices beyond 64 bits. These checks cover known sorts in the active signature;
the Session does not install datatype declarations or expose an Array theory.
An independent 80-case comparison against Z3 5.0.0 matched its sort
acceptance on 49 well-sorted and 31 ill-sorted nominal recursive definitions.
Well-sorted cases received `unsupported` here because execution is unavailable.
The flat QF_LIA reader still covers only its documented grammar subset.
Width limits, unavailable optional features and inconclusive checks are
separate capability limits. This audit does not establish full conformance.

### QF_LIA queries and the solver-specific ALL signature

Section 4.1.6 specifies postorder inline definitions. Section 4.2.6 requires
one interpretation across model queries until the next check or mode change:
`get-model` lists all and only declared functions; `get-assignment` lists all
and only visible Boolean labels; `get-value` returns each requested term at
its own sort. These obligations still apply after `unknown`, although the
interpretation then need not satisfy the assertions. The QF_LIA and ALL wire
tests exercise local and global definitions, mixed ordered replies, independent
production options, query-defined labels, and rollback on a bad query.

Section 4.2.1 defines `ALL` as the most general **solver-supported** logic.
This implementation combines its executable Bool, Int and bounded BV sorts;
metadata no longer describes `ALL` as all theories or as Boolean-only.
The search separates conjuncts and validates their candidate models together,
including mixed `ite` terms and assumptions. A component conflict suffices for
`unsat`; failure to combine candidate models does not. Standalone theory APIs
are not script-level signatures. Quantifiers, general UF and mixed-theory
proof search are not advertised as decision procedures.

**Mandatory behavior audited.** Sections 3.3/3.6 distinguish sort-parameter
shadowing (allowed) from binding a theory function symbol (forbidden).
Duplicate declarations, bad qualifiers, undeclared indexed identifiers,
ill-sorted terms and disallowed query modes give `(error ...)`. A supported
query option cannot be enabled and then disregarded: in strict Boolean mode
an uncertifiable recursive definition that would prevent model inspection is
refused up front if model or assignment production is enabled. Its rejection
leaves the previous model available. Section 4.1.2 permits `unsupported` for
an unimplemented input such as a new non-nullary UF; that response is distinct
from both an erroneous redeclaration and a well-sorted but inconclusive check.
The previously reported continuation and strict file-routing gaps are closed
(see the wire/reader audit above).

**Reproduction.** With the strict CLI, Z3 5.0.0, and the `z3test` revision
pinned below:

| Check | Result |
|---|---|
| `python3 tests/profile_reference.py CLI z3` | 48 QF_LIA/ALL scripts: 144 checks, 48 mixed value lists and 48 assignment lists matched. |
| `python3 tests/sort_reference.py CLI z3` | 207/207 check replies matched. |
| `python3 tests/reference_corpus.py CLI .../regressions/smtlib-qfbv` | 151 `unsat`, 149 `unknown`, no errors (300 files). |
| Same runner on `.../regressions/smtlib-sample/QF_LIA` | Historical run, all 25 labeled `unsat`: 22 `unknown`; before the flat-reader change, three valid `nec-smt/large` files exceeded the 512-level reader limit and exited with an error before checking. The runner correctly exits nonzero; these are neither decisions nor `unknown` replies. |

### Strict protocol and script-level wide BV audit

The reference was the [2024-09-20 SMT-LIB 2.6 release](https://smt-lib.org/papers/smt-lib-reference-v2.6-r2024-09-20.pdf)
(PDF SHA-256 `d26111c0e49f0c655952d78d15ffab3d80c6160963da7411472ab884c5b5675b`).
Figure 4.1 allows `reset-assertions` in start mode. Sections 4.1.4 and 4.2.2
define assertions to include declarations and definitions: strict reset of
the assertion stack removes **local declarations even at its first level**.
Global declarations survive. Strict `push`/`pop` return from query mode to
assert mode even for a count of zero. Compatibility mode preserves its old
first-level and zero-count behavior.

`tests/protocol.cpp::strict_protocol_modes` exercises these rules over the wire,
including invalid commands between successful queries, optional `unsupported`
responses (§4.1.2), start-only options, and the attribute types from §4.2.9.
Checks returning `unknown` enter sat mode (§4.2.5); model responses in that
mode need not satisfy the assertions. An assumption-free strict check with
`:produce-proofs true` reports `unsat` only if a checked proof is available.
`tests/session_bitvector.cpp::wide_session_queries` checks model bits above 64,
mixed-width value replies, named assignments, assumption/core rechecks, and
independently reparses and verifies a proof involving a wide intermediate.

Results with Clang 22.1.8 on Linux:

| Run | Result |
|---|---|
| Standalone CTest | 28/28 passed, including installed CLI/REPL and C/Python consumers. |
| `tests/sort_reference.py` vs Z3 5.0.0 | 207/207 check results matched over 69 scripts, including symbolic widths 65, 127, 128, 129 and 257. |
| Entire `regressions/smtlib-qfbv` directory from [Z3Prover/z3test at `8c1f792`](https://github.com/Z3Prover/z3test/tree/8c1f792bf1e692360c51c1109bf182e2da8ada6d/regressions/smtlib-qfbv) | All 300 inputs expect `unsat`. Strict CLI: **151 `unsat`, 149 `unknown`, 0 wrong answers, 0 errors, 0 timeouts**. Z3 separately returned `unsat` on 299, with one 10-second timeout. |
| All 11 unmodified [SMT-LIB website examples](https://smt-lib.org/examples.shtml) in source order (page SHA-256 `74a39c23d8272da05139938656e2f109b3fdd2d0f895002655bc351f8733822e`) | Examples 1, 2, 8, 9, 10, 11 returned the expected result or valid query response. Example 3 returned `unknown`; 6 returned `unknown` twice. Example 4 requested unsupported `QF_UFLIA` and later issued a context command without a logic. Example 5 set `:produce-models` after `set-logic` (mode error). Example 7 used unsupported uninterpreted-sort constants and then referred to rejected declarations. |

To reproduce the corpus run, compile the CLI as in the next subsection with
`-O2`, check out the pinned `z3test` revision, and run
`python3 tests/reference_corpus.py ./CLI /path/to/z3test/regressions/smtlib-qfbv`.
The runner compares each reply with the benchmark's `:status`, reports
`unknown` and timeouts separately, and uses four workers with a 10-second
timeout per input. This corpus has **no satisfiable cases**; the separate Z3
differential exercises both sat and unsat outcomes. On the first corpus run
five valid scripts exhausted the expanded BV tape while checking the sort of
a `let`. Sort checking now follows binding sorts without building that tape;
exhaustion during a check returns `unknown`.

**Follow-up.** The QF_LIA query and `ALL` issues identified in this run are
addressed in the scalar-profile audit above. The width and search limits remain.

### Sort aliases and qualified identifiers

- Clang 22.1.8: `cmake -S headstone/SMTLIB2 -B build/clang -DCMAKE_CXX_COMPILER=clang++`,
  build, then `ctest --test-dir build/clang --output-on-failure`: **28/28 passed**.
  `tests/session.cpp` covers composed parameter projections, unused malformed
  sort arguments, indexed identifiers, mismatched qualifications, function
  parameters, named terms and scope rollback. The session test also passed
  with Clang `-fsanitize=address,undefined -fno-sanitize-recover=all`
  (`ASAN_OPTIONS=detect_leaks=0`).
- From `headstone/SMTLIB2`, build the CLI with
  `clang++ -std=c++17 -Iinclude -DSMTLIB2_CLI -x c++ include/smtlib2/smtlib2.hpp -o CLI`.
  `python3 tests/sort_reference.py ./CLI z3` compared the strict CLI with
  Z3 5.0.0: **192/192 check-sat responses matched** across 64 scripts
  covering widths 1–64. Both solvers also returned `sat` for
  `third_party/satie/examples/Frontends/sample.smt2` (the repository's ten
  tracked `.smt2` files have identical contents).
- These are fragment tests, not an official SMT-COMP benchmark run. The
  4096-bit Session width limit, restricted LIA execution, and unsupported
  general UF/datatype/quantifier and theory combinations remain.

The strict syntax/protocol and integer arithmetic changes passed all 14 GCC
Debug CTests, including installed CLI/REPL tests for strict syntax and file
output channels. The Firestone and frontend snapshot comparisons passed.
Clang ASan/UBSan runs covered the syntax and Session suites; the parser fuzz
target completed 20,000 sanitizer-backed runs. A 600-case differential over
bounded `QF_LIA` conjunctions with scaled bounds reported no disagreements
with Z3 (234 SAT, 366 UNSAT).

### Twelve-worker gap pass (this revision)

A follow-up pass launched one worker per documented gap. Each delivered a
standalone, opt-in, independently-checked decision procedure (or an additive
core enhancement) with its own test suite; none altered the `Session`
`check-sat` execution path. On the merged tree:

- Full GCC Debug CTest — **26/26 passed** (`smtlib2-final`), including the
  clean-install frontend test and the Python `ctypes` binding test.
- Full Clang `-fsanitize=address,undefined` CTest — **26/26 passed**
  (`smtlib2-san`, `ASAN_OPTIONS=detect_leaks=0`).
- `cmake --build ... --target smtlib2_regenerate_firestone` — both generated
  snapshots reproducible against the local Amalgam8 tool and Libstone tree.
- A single translation unit including the umbrella and **all** new standalone
  headers (`reals/arrays/strings/fp/datatypes/quantifiers/unbounded_lia/types/
  logic/lia_solver/ints`) compiled cleanly, confirming no namespace or ODR
  collision across the new headers.
- New standalone suites, each validated with GCC, Clang ASan/UBSan, `-Wall
  -Wextra -Werror`, and two-TU ODR link: `reals` (QF_LRA Fourier–Motzkin +
  Farkas), `lia` (unbounded QF_LIA, 240-case brute-force differential — 116
  SAT / 124 UNSAT agreed), `arrays` (QF_AX read-over-write + extensionality,
  76 checks), `strings` (bounded word equations, 93 asserts), `fp` (exact
  IEEE-754 value layer), `datatypes` (mutually recursive constructor theory),
  `quantifiers` (500-case differential vs an independent brute-force
  evaluator), `cdcl` (900-case differential vs `BoolSolver`/`ReferenceBoolSolver`),
  `logic_validation` (53-entry catalog), `types` (overloads/hash-consing), and
  `bv_wide` (widths 129/256/512 vs the BitVector oracle, ≤128 regression).
  Each gates SAT/UNSAT on an independent model/certificate checker and returns
  `unknown` rather than fabricating an answer outside its fragment.
- `bindings/python` — the hand-written ctypes wrapper compiled the C ABI into
  a shared object and ran `test.py` ("hand-written ctypes Python binding: ok").
- Session suite re-run under Clang ASan/UBSan — clean.

### LibDSL toolkit pass

Satie's `DSLtk.hpp` is the source of truth for a seven-mixin DSL toolkit;
SMTLIB2 sources it from `firestone/libdsl/LibDSL.hpp`. Because the full C++20
`LibDSL.hpp` is not bundleable, `amalgam8/extract_libdsl.py` produces
`generated_libdsl.hpp` — a reviewed, pinned-hash C++17 extraction of only the
mixin ranges, in the distinct namespace `smtlib2::detail::firestone_dsl`,
with the bundled MIT notice. C++20-only facilities are omitted and documented.
`dsl.hpp` (now in the umbrella) composes the mixins into `TermDSL`/`Cost`,
providing a tested Boolean-term canonicalization DSL that changes no
`Session`/`check-sat` path and claims no conformance. On the merged tree:
- Full GCC Debug CTest — **28/28 passed**; full Clang ASan/UBSan CTest —
  **28/28 passed**.
- `smtlib2_regenerate_firestone` now verifies **three** generated snapshots
  (`generated_firestone.hpp`, `generated_frontend.hpp`, `generated_libdsl.hpp`)
  against pinned source hashes; the LibDSL SHA256 is
  `8cafa81d9a2177afe27d95769e234dc668fe2d7e83c1be3544b59f9abea910e2`.
- `tests/gen_libdsl.cpp` (extraction: reproducible `diff -q`, C++17 compile,
  ASan/UBSan clean, `-Wall -Wextra -Werror` clean, two-TU ODR link) and
  `tests/dsl.cpp` (the bridge: constructors/rendering, terminating canonicalization
  fixpoint, composable predicates, pattern dispatch, width literals, fused
  expressions) both pass.
- A single TU including the umbrella and all standalone headers (now including
  `dsl.hpp`) compiles cleanly; the `smtlib2_installed_frontends` clean-install
  consumer confirms the umbrella still builds with the toolkit included.

These building blocks are additive; they do not change the command matrix in §1
or the supported-subset claims in §4. `TheoryCapabilities` still does not claim
them and full conformance is still not claimed.

The matrix above is backed by executed checks, not by inspection alone. The
four-worker integration was verified on the merged tree:

- `ctest --test-dir merged/build --output-on-failure` — 14/14 (GCC Debug).
- Clang `-fsanitize=address,undefined` ctest — 14/14 (`merged/build-san`,
  `ASAN_OPTIONS=detect_leaks=0`). It exercises the same suite including the
  clean-install consumer and multi-TU inclusion.
- `smtlib2_installed_frontends` — clean-install consumer, CLI and REPL
  compilation, multi-TU inclusion, and a C11 `-fsyntax-only` check of
  `smtlib2_c.h`.
- `smtlib2_c_abi_tests` — C ABI create/execute/responses/error/exit/null-argument
  behaviour, including partial replies before a failing command.
- `cmake --build merged/build-gen --target smtlib2_regenerate_firestone` —
  both generated snapshots are reproducible against the local Amalgam8 tool
  and Libstone tree.
- `bindings/lua` — the checked-in Lua binding compiled against the C ABI with
  Lua 5.4 and ran `test.lua`, printing `generated Lua binding: ok`.
- Normative basis: SMT-LIB 2.6 release 2024-09-20 was fetched through
  `proxychains` and checked for §3.9 command grammar, §4.1 modes/options/info
  flags, §4.2 command semantics and the Core declarations. The 2021-05-12
  release was also read; its differing `:print-success` default is explicitly
  not used.
- `tests/session.cpp::conformance_queries` — all seven standard info flags plus
  the two implementation-specific answers, `:status` retention/reset,
  `:all-statistics` mode gating, named annotations, `get-assignment`, reduced
  `get-unsat-core`, an independently re-parsed and checked `get-proof`,
  duplicate-name rejection and scope-pop behaviour.
- `tests/session.cpp::named_annotations_and_info_modes` — active-scope name
  reuse after `pop`/`reset-assertions`, fresh-symbol rejection, closed-term
  validation, zero-attribute annotations, the QF_BV fragment's standard
  arity/binding grammar, non-Bool named BV terms, unsupported inline definitions
  outside assertions, and the unsupported standard option.
- `tests/session.cpp::protocol_phase_and_response_audit` and
  `options_that_gate_queries_are_independent` — start-mode option gating,
  `get-assignment` independence from `:produce-models`, duplicate `set-logic`,
  post-exit errors and `:print-success` timing.
- `tests/syntax.cpp` and `tests/fuzz_parser.cpp` — typed-syntax round trips for
  all 30 commands and the four documented concrete-syntax extensions.
- `tests/elaboration.cpp` — Core identity-extension arities, empty `let`,
  frozen z3 truth vectors and a 16,000-comparison QF_UF differential.
- `tests/bitvector.cpp` and `tests/session_bitvector.cpp` — `(_ bvN w)` modulo
  semantics, `bvcomp`, categorized fragment errors, 548 frozen z3 ground values,
  bit-blasted 17/65-bit boundaries, and Session/API agreement.
- `tests/protocol.cpp` — wire error policies, `:error-behavior` reporting,
  output-channel validation, command framing and deterministic replay.
- QF_BV proofs are re-parsed from the emitted text and accepted by the
  independent `check_unsat_certificate` in the regression suite; a malformed or
  truncated certificate is rejected.
- A separate random satisfiability harness ran four 300-script seeds against
  z3 5.0.0: 1,011 generated scripts were checked after z3-error cases were
  skipped, with **0 sat/unsat mismatches**. Skips were ill-sorted generated
  terms rejected by both solvers; they are not hidden disagreements.
- `logic.hpp` and `ints.hpp` — `QF_LIA` conjunctions and logic enforcement are
  covered by session tests, including unknown and unsupported paths.
- `lua` validation of `SMTLIB2.xbind` against the repository's `lxbind`
  `validate_library` and the earlier Clang sanitizer finding of a
  heap-use-after-free in annotation-chain traversal remain part of the
  component's history; they were not rerun in this four-worker pass.

## 8. Closure

The command/response surface of the SMT-LIB 2.6 script language is covered for
the supported fragment: every standard command either executes under stated
preconditions or returns an explicit categorized error, all seven standard info
flags are answered, all production options are recognized, and the three
model-related queries produce checked results rather than fabricated ones. The
term-language and solver-cap deviations D5, D6, D10, D11, D12, D13 and the xbind
contract blocker are closed with code and tests. D14–D19 record the remaining
supersets, extensions, restrictions and unsupported features explicitly rather
than treating them as conformance.

Full SMT-LIB 2.6 conformance remains **open and is not claimed**. A
twelve-worker pass (§7) added standalone, opt-in, independently-checked
decision procedures for Reals, unbounded LIA, arrays, strings, FP, datatypes
and quantifiers, plus additive core enhancements (CDCL/DPLL(T) registry,
53-logic catalog, typed-arena overloads/hash-consing, arbitrary-width BV API,
Python ctypes binding). These close the *availability* of those theories as
validated building blocks, but they are not composed into `Session`'s
`check-sat` path, so end-to-end theory coverage, multi-theory DPLL(T)
combination and complete per-logic decision procedures remain open. The
protocol gaps in the ledger and the restricted `Session`-reachable theory
coverage in §4 remain separate work. Future changes should update this matrix,
`README.md`, `AGENTS.md` and the `@implstring` contracts together.

## 9. Revision history

This matrix replaced an earlier "closed off" claim. A ten-worker remediation
run then closed D11 and D12, added opt-in concrete recovery (D9), a 128-bit
extended bit-vector API, generated Lua bindings, output-channel validation,
partial logic enforcement (D2), partial recursive/sort definitions (D4), QF_BV
refutations (D7) and a finite-box `QF_LIA` fragment (D1). D1, D2, D4 and D7
therefore moved from "open" to "partially implemented"; none of them is closed.

A later four-worker pass (w1: concrete/typed syntax; w2: Core elaboration; w3:
QF_BV; w4: commands/options) patched the remaining command and theory defects,
added differential regressions, and used `proxychains` to retrieve the pinned
SMT-LIB 2.6 release 2024-09-20. That standard text corrected several earlier
worker claims: bare `push`/`pop`, empty `let`, zero-attribute annotations and
zero/one-argument Core identity forms are extensions, not standard forms; the
`:print-success` default is `false` only in the 2024 release; and
`check-sat-assuming` remains a deliberate superset of the standard grammar.
The integration pass also fixed `:named` active-scope reuse, non-Bool named
terms, start-mode option gating, `reset-assertions` first-level declarations,
`:all-statistics` mode gating and the unsupported standard option's default
response. All documentation and `@implstring` contracts were reconciled with
the executed behavior.

A subsequent twelve-worker pass (one worker per remaining gap) added the
standalone opt-in decision procedures and additive core enhancements described
in §7 and §8: `reals.hpp`, `unbounded_lia.hpp`, `arrays.hpp`, `strings.hpp`,
`fp.hpp`, `datatypes.hpp`, `quantifiers.hpp`, the `CDCLBoolSolver`/
`TheoryPluginRegistry` in `solver.hpp`, the logic catalog in `logic.hpp`,
Core overloads/hash-consing in `types.hpp`, the arbitrary-width BV API in
`bv_solver.hpp`/`bv_bitblast.hpp`, and a hand-written Python ctypes binding.
All new headers are opt-in and outside the umbrella; `Session`'s command
matrix and `check-sat` execution path were deliberately left unchanged. GCC
and Clang ASan/UBSan CTest both reached 26/26, and the Firestone snapshot and
combined-header compile remained reproducible. D1, D2, D4, D7 and D19 were
reworded to record the new building blocks explicitly; full conformance is
still not claimed.

A follow-up pass used satie's `DSLtk.hpp` as the source of truth for a
seven-mixin DSL toolkit and sourced it from `firestone/libdsl/LibDSL.hpp`
(per the request to "use LibDSL.hpp in SMTLIB2"). Because the full C++20
header is not bundleable, it added `amalgam8/extract_libdsl.py` →
`generated_libdsl.hpp` (a reviewed, pinned-hash C++17 extraction in a distinct
namespace), plus `dsl.hpp` (now in the umbrella) composing the mixins into a
tested Boolean-term canonicalization DSL. The `smtlib2_regenerate_firestone`
target gained a third snapshot check; `tests/gen_libdsl.cpp` and
`tests/dsl.cpp` were added. GCC and Clang ASan/UBSan CTest both reached 28/28
and the clean-install consumer still builds the umbrella. The toolkit is a
building block and changes no `check-sat` path; full conformance is still not
claimed.
