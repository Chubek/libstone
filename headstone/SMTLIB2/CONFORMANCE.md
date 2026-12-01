# SMT-LIB 2.6 conformance status

**This document does not claim conformance.** It records, command by command,
what this component implements against the SMT-LIB 2.6 script/command language,
what it explicitly rejects, and why full conformance is out of scope. The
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

Full SMT-LIB 2.6 conformance would require a decision procedure for every
declared logic and every sort in the standard — Core, Ints, Reals, floating
point, strings, arrays, datatypes, uninterpreted functions with arguments,
bit-vectors of arbitrary width, and quantifiers — plus recursive definitions,
model construction for all of them and proof production for each. This
component is a bounded Boolean and `QF_BV` foundation. No amount of command
processing can supply those theories. Any statement that this library is
"SMT-LIB 2.6 conformant" would be false.

§6 records which deviations have been closed since this matrix was first
published and which remain open.

## 1. Command matrix

Legend: **S** = executed with the stated preconditions; **P** = parsed into
typed syntax but not executed (categorized `unsupported` error); **U** =
rejected with a categorized `unsupported` error.

| # | Command | Status | Preconditions / response |
|---|---|---|---|
| 1 | `assert` | S | Boolean or `QF_BV` term. `:named` annotations are peeled for execution, retained by `get-assertions`, and drive `get-assignment`/`get-unsat-core`. |
| 2 | `check-sat` | S | Returns `sat`, `unsat` or `unknown`; `sat` carries a validated model. |
| 3 | `check-sat-assuming` | S / D | Arbitrary Boolean terms, including compound formulas and `QF_BV` comparisons. This is a deliberate superset of the standard's `⟨prop_literal⟩*` grammar (`symbol` or `(not symbol)`), recorded as deviation D14. |
| 4 | `declare-const` | S | `Bool`, or `(_ BitVec n)` with `1 ≤ n ≤ 64` under `QF_BV`. |
| 5 | `declare-datatype` | P | Typed syntax only; datatypes are not executed. |
| 6 | `declare-datatypes` | P | Typed syntax only. |
| 7 | `declare-fun` | S / U | Nullary functions only; non-nullary signatures are rejected. |
| 8 | `declare-sort` | P | Typed syntax only. |
| 9 | `define-fun` | S / U | Nonrecursive definitions with sort-checked parameters: all-Bool fragment, plus `Bool` and 1–64-bit `(_ BitVec n)` parameters under `QF_BV`. QF_BV calls expand into simultaneous `let`s. QF_LIA definitions, QF_BV recursion and widths above 64 are unsupported. |
| 10 | `define-fun-rec` | P | Typed syntax only; recursion is not executed. |
| 11 | `define-funs-rec` | P | Typed syntax only. |
| 12 | `define-sort` | P | Typed syntax only. |
| 13 | `echo` | S | Returns the string literal with doubled quotes. |
| 14 | `exit` | S | Resets all state and marks the session exited; later commands are errors. |
| 15 | `get-assertions` | S | Requires `:produce-assertions`. |
| 16 | `get-assignment` | S | Requires `:produce-assignments` and a current `sat`; `:produce-models` is independent. Reports closed Boolean named terms; named terms of other supported sorts are skipped. |
| 17 | `get-info` | S | All seven standard info flags are answered, including `:assertion-stack-levels`; the implementation-specific `:smt-lib-version` and `:status` answers are also retained. Unknown keywords give an `unsupported` error. |
| 18 | `get-model` | S | Requires `:produce-models` and a current `sat`. Boolean models include `define-fun` forms for declared definitions. |
| 19 | `get-option` | S | Thirteen recognized predefined options; `:reproducible-resource-limit` reports its standard default `0` but cannot be set; unknown options give an `unsupported` error. |
| 20 | `get-proof` | S / U | Requires `:produce-proofs` and a current `unsat`. Emits an independently re-checkable CNF refutation for Boolean and QF_BV `unsat`; a separately budgeted exhaustion is an `unsupported` error, never a fabricated proof. |
| 21 | `get-unsat-assumptions` | S | Requires `:produce-unsat-assumptions` and an immediately preceding `check-sat-assuming` that returned `unsat`. The set is reduced by bounded deletion rechecks. |
| 22 | `get-unsat-core` | S | Requires `:produce-unsat-cores` and a current `unsat`. The named core is reduced by bounded deletion rechecks. |
| 23 | `get-value` | S | Requires `:produce-models` and a current `sat`. |
| 24 | `pop` | S | Bounded to 1025 scopes; excess is a resource-limit error. The standard grammar requires a numeral; bare `(pop)` is a documented extension defaulting to 1. |
| 25 | `push` | S | Bounded to 1025 scopes. Bare `(push)` is the same extension. |
| 26 | `reset` | S | Clears options, declarations, assertions, assumptions, results and the declared logic. |
| 27 | `reset-assertions` | S | Keeps options and first-level declarations; removes assertions, all assertion-stack levels beyond the first, and declarations from popped levels (unless `:global-declarations` is true). |
| 28 | `set-info` | S / D | Validates `:smt-lib-version 2.6` and `:status`; other attributes are retained as metadata only. A valueless attribute such as `(set-info :status)` is rejected here, although §3.4 permits a bare keyword attribute — deviation D16. |
| 29 | `set-logic` | S / U | Accepts `QF_UF`, `QF_BV`, `QF_LIA` and the `ALL` union; other logics give an `unsupported` error. A second `set-logic` before a full `reset` is a semantic `logic has already been set` error. A declared logic is enforced against its admitted sorts and operators; omitting it keeps compatibility mode — see D2. |
| 30 | `set-option` | S / U | Thirteen recognized predefined options; `:reproducible-resource-limit` and other options give an `unsupported` error. Mode:start options are restricted as described in §2. |

All 30 commands are parsed into typed syntax by `parse_script`. The typed layer
also accepts the four nonstandard extensions listed in D15. Executed commands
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
| `:interactive-mode` | S | `false` | Recorded and reported; gates nothing. |
| `:verbosity` | S | `0` | Numeral; `0` is an implementation choice because the 2024 release has no standard default. Recorded and reported by `get-option`; may be set at any point. |
| `:random-seed` | S | `0` | Numeral; start-mode only. Recorded and reported by `get-option`. |
| `:reproducible-resource-limit` | U | `0` | Standard optional option. `get-option` reports the default `0`; `set-option` is a categorized `unsupported` error because the resource-limit semantics are not implemented. |
| `:diagnostic-output-channel` | S / U | `"stderr"` | Standard channel strings are validated and reported; redirection to any other destination is a categorized `unsupported` error, never a silent no-op. |
| `:regular-output-channel` | S / U | `"stdout"` | As above, for the response channel. |

The mode:start options (`:produce-*`, `:global-declarations`,
`:interactive-mode`, `:random-seed`) may be set only in start mode. Start mode
ends at `set-logic`, or in compatibility mode at the first check command;
`:global-declarations` must additionally precede declarations. `:verbosity`,
the channel options and `:print-success` may be set later. `:verbosity`,
`:random-seed` and `:reproducible-resource-limit` accept only numerals. The two
output-channel options remain unsupported: this library does not own the output
streams — `run_protocol` writes to an `std::ostream` supplied by the caller and
the CLI writes to stdout/stderr — so accepting a channel name without
redirecting it would be a silent no-op. Rejecting an unsupported option with an
error is permitted by the standard; silently ignoring one is not, and this
implementation does not ignore any.

## 3. Info keywords

| Keyword | Response |
|---|---|
| `:name` | `"SMTLIB2"` |
| `:version` | `"0.1.0"` |
| `:authors` | `"Libstone"` |
| `:error-behavior` | `continued-execution` from a standalone `Session` (a caller catches the error and may issue another command); `immediate-exit` from the wire driver, whose framing and resource errors terminate the stream — see D12. |
| `:assertion-stack-levels` | Numeral equal to the number of levels besides the first assertion level. |
| `:smt-lib-version` | `2.6` — implementation-specific keyword answer, retained deliberately. |
| `:status` | The value set by `set-info :status`; a semantic error if unset. Implementation-specific keyword answer. |
| `:reason-unknown` | Requires a current `unknown` result; otherwise a semantic error. |
| `:all-statistics` | `()` — no statistics are collected; permitted only after a `sat` or `unsat` check result. |

The seven standard flags are all recognized; `:smt-lib-version` and `:status`
are two additional, deliberately retained implementation answers. An
unrecognized keyword produces a categorized `unsupported` error.

## 4. Terms, sorts and theories

| Area | Status |
|---|---|
| Core Boolean connectives (`not`, `and`, `or`, `xor`, `=>`, `=`, `distinct`, `ite`, `true`, `false`) | S with binary declarations and the standard n>2 associative/chainable/pairwise sugar; `=>` is right-associative. Zero/one-argument `and`/`or`/`xor`/`distinct` are documented identity extensions in the Boolean fragment only — D15. |
| Simultaneous `let`, lexical shadowing, nonrecursive Boolean `define-fun` | S in the Boolean fragment. An empty binding list is a documented extension there only — D15; the QF_BV tape keeps the standard one-or-more binding grammar. |
| Simultaneous `let` and nonrecursive Bool/BV `define-fun` | S in `QF_BV`; QF_BV recursion and QF_LIA definitions are unsupported. |
| Sorted terms, attributes, qualified/indexed identifiers, annotations, `match`, `par`, quantifiers, recursive definitions | Parsed into typed syntax; execution is unsupported. |
| `Bool` and 1–64-bit `(_ BitVec n)` sorts through `Session`; the extended BV API accepts up to 128 bits | S. Strict single-sort operand typing; `(_ bvN w)` denotes `N mod 2^w`, `#b`/`#x` retain exact digit-count width, and widths above the caps are unsupported rather than silently truncated. |
| `Int` with `+`, `-`, `<=`, `<`, `>=`, `>`, `=`, `distinct` and integer literals under `QF_LIA` | S for conjunctions whose finite bounds are derivable from unit-coefficient constraints; other shapes return `unknown`. |
| `declare-sort`, `define-sort`, one active `define-fun-rec` with bounded unfolding | S in the Boolean fragment. |
| Reals, Arrays, FP, Strings, datatype theory, UF with arguments, quantifiers, unbounded `QF_LIA`, logics other than `QF_UF`/`QF_BV`/`QF_LIA`/`ALL` | U. |
| `QF_BV` operations | See `README.md`. `bvcomp` is supported with equal-width BV operands and a width-1 BV result; `bv2nat` and `(_ int2bv w)` remain unsupported because they cross into `Int`. Bit-blasting above 16 referenced bits is reachable from `Session` up to 64 referenced bits. |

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
most 64 rechecks per query), so each is *locally minimal*: removing any single
remaining element makes the set satisfiable again. Global minimality is not
claimed. An exhausted recheck budget leaves a valid, possibly larger set.

Errors are `smtlib2::Error` values with an `ErrorCategory` (`lexical`, `syntax`,
`resource_limit`, `semantic`, `unsupported`, or legacy `unspecified`). The CLI,
the wire driver and the optional C ABI render them as SMT-LIB `(error "...")`
responses or as a borrowed diagnostic; direct `Session::execute` throws — see
D9.

## 6. Deviation ledger

### Closed in this revision

- **D5 — non-minimal `get-unsat-assumptions`.** Closed to local minimality by
  bounded deletion rechecks. The restriction that the preceding check must be
  `check-sat-assuming` is retained as an explicit solver choice.
- **D6 — non-minimal `get-unsat-core`.** Closed to local minimality by bounded
  deletion rechecks over named assertions.
- **D10 — `Session` QF_BV 16-bit cap.** Closed: `Session` now passes up to 64
  referenced bits, so script-level checks reach the bit-blasted backend. The
  C++ `bv_solver::check` cap remains caller-controlled.
- **D11 — `:produce-models` default.** Closed: it defaults to the standard
  `false`.
- **D12 — `:error-behavior`.** Closed: a standalone `Session` reports
  `continued-execution` and the wire driver reports `immediate-exit`.
- **D13 — typed options unsupported.** Partially closed: `:verbosity`,
  `:random-seed`, the output-channel options and all production options are
  validated and reported. Output-channel redirection remains unsupported for
  the reason in §2.
- **xbind — no contract, no bindings.** Closed at the contract level: a real C
  ABI (`smtlib2_c.h` plus the single implementation TU `smtlib2_c.cpp`) and a
  schema-validated `SMTLIB2.xbind` exist. A generated Lua binding is checked
  into `bindings/lua`; no other emitter is shipped.
- **Four-worker pass — command/option/BV defects.** `:assertion-stack-levels`
  is implemented; a second `set-logic` has an accurate semantic diagnostic;
  `get-assignment` no longer requires `:produce-models`; mode:start options are
  gated by start mode; `reset-assertions` retains first-level declarations;
  `define-fun` works under `QF_BV`; `bvcomp` and decimal-literal modulo
  semantics are implemented; BV fragment errors are categorized; and
  `:reproducible-resource-limit` reports its default without pretending to
  implement it. Each has a regression test in §7.

### Still open and documented deviations

- **D1 — No general theory solving.** Only bounded Boolean, `QF_BV` and a
  finite-box `QF_LIA` conjunction fragment are decided. Reals, arrays, FP,
  strings, datatype theory, uninterpreted functions with arguments, quantifiers
  and unbounded integer arithmetic are unimplemented, so full SMT-LIB 2.6
  conformance is still not claimed.
- **D2 — logic validation is partial.** `QF_UF`, `QF_BV`, `QF_LIA` and `ALL`
  are registered and enforced against the implemented fragments, and
  `LogicMode::require_explicit` makes `set-logic` mandatory. `ALL` is still
  Boolean-only, and validation covers what is implemented rather than complete
  SMT-LIB logic definitions.
- **D4 — recursive definitions and sorts are partial.** One active
  `define-fun-rec` with bounded unfolding, `declare-sort` and `define-sort` are
  supported for the Boolean fragment. Mutual recursion, the datatype theory,
  executable non-Boolean sorts and sort declarations under `QF_BV` are not.
- **D7 — proof availability.** Boolean and QF_BV refutations are emitted and
  independently re-checkable, but certificate generation has its own budget and
  can be unavailable; the result is then a categorized `unsupported` error.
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
  implementation elaborates arbitrary Boolean terms, including compound
  formulas and `QF_BV` comparisons. The superset is retained and tested; it is
  not a conformance closure.
- **D15 — four concrete-syntax extensions.** The Boolean fragment accepts
  zero-argument applications of `and`/`or`/`xor`/`distinct` as identity forms
  and an empty `let` binding list; the QF_BV tape deliberately keeps the
  standard arities there and rejects these forms. The typed/command layer also
  accepts a zero-attribute `(! term)` annotation and bare `(push)`/`(pop)`
  defaulting to 1. SMT-LIB 2.6 requires one argument, one binding, one
  attribute and one numeral respectively. These are documented extensions, not
  claims of standard conformance.
- **D16 — valueless `set-info`/`set-option` attributes are rejected.** §3.4
  permits a bare keyword attribute, and `(set-info ⟨keyword⟩)` is grammatical;
  this implementation requires a value for both commands. z3 5.0.0 also
  rejects these forms, but the restriction is recorded rather than hidden.
- **D17 — `:named` inline definitions are partial.** SMT-LIB 2.6 allows a
  `:named` annotation on any closed subterm in a command argument and defines
  it as a fresh nullary function symbol. This implementation expands named
  terms only in assertions, requires closed well-sorted terms of any supported
  sort, keeps labels unique among active named terms and fresh against the
  current signature, and permits reuse after `pop`/`reset-assertions`. Named
  annotations in other command arguments raise categorized `unsupported`
  errors.
- **D18 — solver-choice restrictions.** `get-unsat-assumptions` requires an
  immediately preceding `check-sat-assuming`, and unsat cores/assumptions are
  locally rather than globally minimal. Both are permitted choices.
- **D19 — output channels and width caps.** Redirection of
  `:diagnostic-output-channel`/`:regular-output-channel` is unsupported;
  `Session` caps bit-vectors at 64 bits and the extended API at 128. Reals,
  arrays, datatypes, FP, strings, quantifiers and generated bindings for
  targets other than Lua remain unimplemented.

## 7. Verification evidence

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

Full SMT-LIB 2.6 conformance remains **open and is not claimed**, because the
theory and term coverage in §4 is incomplete: implementing Ints/Reals/Arrays/
FP/Strings/Datatypes/quantifiers, recursive definitions and arbitrary-width
bit-vectors requires decision procedures this component does not have. Any
future work that closes that gap must add those procedures, model construction
and proofs, and must update this matrix, `README.md`, `AGENTS.md` and the
`@implstring` contracts together.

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
