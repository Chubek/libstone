# SMT-LIB 2.6 conformance status

**This document does not claim conformance.** It closes the question by recording,
command by command, what this component implements against the SMT-LIB 2.6
script/command language, what it explicitly rejects, and why full conformance
is out of scope. The command inventory is the 30 standard commands enumerated in
`include/smtlib2/lexer.hpp` (`detail::commands`); the option and info-keyword
inventories are the standard `:produce-*`, output-channel and `get-info` names.
Where the standard leaves a choice to the solver, the choice made here is
stated below rather than hidden.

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
| 3 | `check-sat-assuming` | S | Arbitrary Boolean terms, including compound formulas and `QF_BV` comparisons. Earlier versions accepted only propositional literals; that hole is closed. |
| 4 | `declare-const` | S | `Bool`, or `(_ BitVec n)` with `1 ≤ n ≤ 64` under `QF_BV`. |
| 5 | `declare-datatype` | P | Typed syntax only; datatypes are not executed. |
| 6 | `declare-datatypes` | P | Typed syntax only. |
| 7 | `declare-fun` | S / U | Nullary functions only; non-nullary signatures are rejected. |
| 8 | `declare-sort` | P | Typed syntax only. |
| 9 | `define-fun` | S / U | Boolean, nonrecursive, with sort-checked parameters. Rejected under `QF_BV`. |
| 10 | `define-fun-rec` | P | Typed syntax only; recursion is not executed. |
| 11 | `define-funs-rec` | P | Typed syntax only. |
| 12 | `define-sort` | P | Typed syntax only. |
| 13 | `echo` | S | Returns the string literal with doubled quotes. |
| 14 | `exit` | S | Resets all state and marks the session exited; later commands are errors. |
| 15 | `get-assertions` | S | Requires `:produce-assertions`. |
| 16 | `get-assignment` | S | Requires `:produce-assignments`, model production and a current `sat`. Reports named Boolean terms; non-Boolean named terms are skipped. |
| 17 | `get-info` | S | All eight standard keywords; unknown keywords give an `unsupported` error. |
| 18 | `get-model` | S | Requires `:produce-models` and a current `sat`. Boolean models include `define-fun` forms for declared definitions. |
| 19 | `get-option` | S | Eleven recognized options; unknown options give an `unsupported` error. |
| 20 | `get-proof` | S / U | Requires `:produce-proofs` and a current `unsat`. Emits an independently re-checkable CNF refutation for Boolean and QF_BV `unsat`; a separately budgeted exhaustion is an `unsupported` error, never a fabricated proof. |
| 21 | `get-unsat-assumptions` | S | Requires `:produce-unsat-assumptions` and an immediately preceding `check-sat-assuming` that returned `unsat`. The set is reduced by bounded deletion rechecks. |
| 22 | `get-unsat-core` | S | Requires `:produce-unsat-cores` and a current `unsat`. The named core is reduced by bounded deletion rechecks. |
| 23 | `get-value` | S | Requires `:produce-models` and a current `sat`. |
| 24 | `pop` | S | Bounded to 1025 scopes; excess is a resource-limit error. |
| 25 | `push` | S | Bounded to 1025 scopes. |
| 26 | `reset` | S | Clears options, declarations, assertions, assumptions, results and the declared logic. |
| 27 | `reset-assertions` | S | Keeps options and declarations. |
| 28 | `set-info` | S | Validates `:smt-lib-version 2.6` and `:status`; other attributes are retained as metadata only. |
| 29 | `set-logic` | S / U | Accepts `QF_UF`, `QF_BV`, `QF_LIA` and the `ALL` union; other logics give an `unsupported` error. A declared logic is enforced against its admitted sorts and operators; omitting it keeps compatibility mode — see D2. |
| 30 | `set-option` | S / U | Eleven recognized options; other options give an `unsupported` error. |

All 30 commands are parsed into typed syntax by `parse_script`. Executed
commands are validated before any state changes; a failed command leaves the
current context and last result intact.

## 2. Options

| Option | Status | Default | Effect |
|---|---|---|---|
| `:print-success` | S | `false` | May be set at any point; emits `success` for successful commands. |
| `:produce-models` | S | `false` | Gates `get-model`/`get-value`; the standard default. |
| `:produce-assertions` | S | `false` | Gates `get-assertions`. |
| `:produce-unsat-assumptions` | S | `false` | Gates `get-unsat-assumptions`. |
| `:produce-assignments` | S | `false` | Gates `get-assignment`. |
| `:produce-unsat-cores` | S | `false` | Gates `get-unsat-core`. |
| `:produce-proofs` | S | `false` | Gates `get-proof`. |
| `:global-declarations` | S | `false` | Keeps declarations across `pop` and `reset-assertions`. |
| `:interactive-mode` | S | `false` | Recorded and reported; gates nothing. |
| `:verbosity` | S | `0` | Numeral; recorded and reported by `get-option`. |
| `:random-seed` | S | `0` | Numeral; recorded and reported by `get-option`. |
| `:diagnostic-output-channel` | S / U | `"stderr"` | Standard channel strings are validated and reported; redirection to any other destination is a categorized `unsupported` error, never a silent no-op. |
| `:regular-output-channel` | S / U | `"stdout"` | As above, for the response channel. |

`:verbosity` and `:random-seed` accept only numerals and must be set before the
context starts. The two output-channel options remain unsupported: this
library does not own the output streams — `run_protocol` writes to an
`std::ostream` supplied by the caller and the CLI writes to stdout/stderr — so
accepting a channel name without redirecting it would be a silent no-op.
Rejecting an unsupported option with an error is permitted by the standard;
silently ignoring one is not, and this implementation does not ignore any.

## 3. Info keywords

| Keyword | Response |
|---|---|
| `:name` | `"SMTLIB2"` |
| `:version` | `"0.1.0"` |
| `:authors` | `"Libstone"` |
| `:error-behavior` | `continued-execution` from a standalone `Session` (a caller catches the error and may issue another command); `immediate-exit` from the wire driver, whose framing and resource errors terminate the stream — see D12. |
| `:smt-lib-version` | `2.6` |
| `:status` | The value set by `set-info :status`; a semantic error if unset. |
| `:reason-unknown` | Requires a current `unknown` result; otherwise a semantic error. |
| `:all-statistics` | `()` — no statistics are collected. |

An unrecognized keyword produces a categorized `unsupported` error.

## 4. Terms, sorts and theories

| Area | Status |
|---|---|
| Core Boolean connectives (`not`, `and`, `or`, `xor`, `=>`, `=`, `distinct`, `ite`, `true`, `false`) | S, with SMT-LIB arities, chainability and right-associative `=>`. |
| Simultaneous `let`, lexical shadowing, nonrecursive Boolean `define-fun` | S in the Boolean fragment. |
| Simultaneous `let` | S in `QF_BV`; `define-fun` is not. |
| Sorted terms, attributes, qualified/indexed identifiers, annotations, `match`, `par`, quantifiers, recursive definitions | Parsed into typed syntax; execution is unsupported. |
| `Bool` and 1–64-bit `(_ BitVec n)` sorts through `Session`; the extended BV API accepts up to 128 bits | S. Strict single-sort typing; no coercion, no silent truncation. |
| `Int` with `+`, `-`, `<=`, `<`, `>=`, `>`, `=`, `distinct` and integer literals under `QF_LIA` | S for conjunctions whose finite bounds are derivable from unit-coefficient constraints; other shapes return `unknown`. |
| `declare-sort`, `define-sort`, one active `define-fun-rec` with bounded unfolding | S in the Boolean fragment. |
| Reals, Arrays, FP, Strings, datatype theory, UF with arguments, quantifiers, unbounded `QF_LIA`, logics other than `QF_UF`/`QF_BV`/`QF_LIA`/`ALL` | U. |
| `QF_BV` operations | See `README.md`. Bit-blasting above 16 referenced bits, now also reachable from `Session` up to 64 referenced bits. |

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

- **D3 — `check-sat-assuming` propositional literals only.** Closed: arbitrary
  Boolean terms are now elaborated and checked in both the Boolean and `QF_BV`
  paths. `(check-sat-assuming ((=> p q) (not q) p))` is accepted and unsat.
- **D5 — non-minimal `get-unsat-assumptions`.** Closed to local minimality by
  bounded deletion rechecks. The restriction that the preceding check must be
  `check-sat-assuming` is retained as an explicit solver choice.
- **D6 — non-minimal `get-unsat-core`.** Closed to local minimality by bounded
  deletion rechecks over named assertions.
- **D10 — `Session` QF_BV 16-bit cap.** Closed: `Session` now passes up to 64
  referenced bits, so script-level checks reach the bit-blasted backend. The
  C++ `bv_solver::check` cap remains caller-controlled.
- **D13 — typed options unsupported.** Partially closed: `:verbosity` and
  `:random-seed` are recognized, validated, stored and reported. The two
  output-channel options remain explicitly unsupported for the reason in §2.
- **xbind — no contract, no bindings.** Closed at the contract level: a real C
  ABI (`smtlib2_c.h` plus the single implementation TU `smtlib2_c.cpp`) and a
  schema-validated `SMTLIB2.xbind` now exist. Generated bindings are produced
  by the XBind tool from that contract and are **not** checked into this
  component; no binding functionality is claimed beyond the C ABI.

### Still open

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
- **D11 — closed.** `:produce-models` now defaults to the standard `false`.
- **D12 — closed.** `:error-behavior` reports `continued-execution` for a
  standalone `Session` and `immediate-exit` for the wire driver, matching what
  each front end actually does.

Also open, from §4: arbitrary-width bit-vectors beyond the extended 128-bit API
(`Session` remains capped at 64 bits), Reals/arrays/datatypes/FP/strings/
quantifiers, and generated bindings for targets other than Lua.

## 7. Verification evidence

The matrix above is backed by executed checks, not by inspection alone:

- `ctest --test-dir build/smtlib2 --output-on-failure` — 14/14 (GCC Debug).
- Clang `-fsanitize=address,undefined` ctest — 14/14. It caught and led to the
  fix of a heap-use-after-free in annotation-chain traversal.
- `smtlib2_installed_frontends` — clean-install GCC/Clang consumer, CLI and REPL
  compilation, multi-TU inclusion, and a C11 `-fsyntax-only` check of
  `smtlib2_c.h`.
- `smtlib2_c_abi_tests` — C ABI create/execute/responses/error/exit/null-argument
  behaviour, including partial replies before a failing command.
- `tests/session.cpp::conformance_queries` — all eight info keywords, `:status`
  retention/reset, named annotations (including nested ones), `get-assignment`,
  reduced `get-unsat-core`, an independently re-parsed and checked `get-proof`,
  malformed-certificate rejection, duplicate-name rejection, empty cores,
  scope-pop behaviour, and QF_BV named Boolean terms.
- `tests/session.cpp::closed_conformance_holes` — arbitrary Boolean and QF_BV
  assumptions, reduced unsat assumptions, typed options and their validation,
  and a 20-bit script-level `QF_BV` check that reaches bit-blasting.
- `tests/protocol.cpp` — wire error policies, `:error-behavior` reporting,
  output-channel validation, command framing and deterministic replay.
- QF_BV proofs are re-parsed from the emitted text and accepted by the
  independent `check_unsat_certificate` in the regression suite; a malformed or
  truncated certificate is rejected.
- `tests/syntax.cpp` — typed-syntax round trips for all 30 commands and
  compound assumption terms.
- `lua` validation of `SMTLIB2.xbind` against the repository's `lxbind`
  `validate_library`: 7 functions, 9 targets.
- `smtlib2_regenerate_firestone` — both generated snapshots reproducible.
- `bindings/lua` — the generated Lua binding builds against the C ABI and
  passes its standalone test; `bindings/README.md` records how it is generated.
- `logic.hpp` and `ints.hpp` — `QF_LIA` conjunctions and logic enforcement are
  covered by session tests, including unknown and unsupported paths.

## 8. Closure

The command/response surface of the SMT-LIB 2.6 script language is covered for
the supported fragment: every standard command either executes under stated
preconditions or returns an explicit categorized error, all eight standard info
keywords are answered, all production options are recognized, and the three
model-related queries produce checked results rather than fabricated ones. The
term-language and solver-cap deviations D3, D5, D6, D10, D13 and the xbind
contract blocker are closed with code and tests.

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
