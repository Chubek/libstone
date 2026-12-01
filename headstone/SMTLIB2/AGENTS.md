# Completing Headstone SMTLIB2

This directory is an independent C++17 header-only SMT-LIB 2 library. The
checked-in scaffold is **not SMT-LIB conformant and not a production solver**.
Read the `@implstring` doc comments in each header as implementation contracts.
Keep this file and those comments synchronized with actual behavior and tests.
Do not describe an interface, theory or logic as implemented until its entire
execution path has been validated.

## Non-negotiable boundaries

- Consumers need only `include/smtlib2/` and the C++17 standard library. Avoid
  runtime subprocesses, mandatory link dependencies, repository-relative
  includes, and direct use of `third_party/satie` or its code. Satie's design
  may be studied as inspiration; do not copy implementation without review.
- Amalgam8 is a build-time generator. The current `.am8` bundles Firestone's
  BigInt, and `theory.hpp` exposes it. Keep bundled license notices. Review and
  test each additional Firestone or other Pebble dependency before bundling;
  Amalgam8's dependency catalog and bundle eligibility govern what is feasible.
  Firestone LibDSL powers Amalgam8's frontend; investigate `liblr`, `libtype`,
  `libsema`, `libir`, `librewrite`, and `libbignum` for suitable development
  facilities, without making the consumer depend on the repository. Avoid
  duplicating or redefining Firestone namespaces when mixing generated bundles.
- Do not silently produce `sat` or `unsat` for unsupported features. `unknown`
  must remain distinct from errors, and SAT answers require a model consistent
  with all assertions. Resource exhaustion, unsupported theory combinations,
  and incomplete proof searches must never masquerade as `unsat`.
- Preserve C++17 compatibility, header-only ODR safety across translation
  units, per-session ownership, deterministic results, and useful source spans.
  Do not create global mutable solver state. Validate before mutating a command.

## Present behavior and known gaps

SMT-LIB 2.6 is the target specification for syntax and protocol. This is a
compatibility target, not a conformance claim; see `CONFORMANCE.md` for the
authoritative command, option and deviation matrix and `README.md` for the
supported subset. The C++17 header-only foundation decides only bounded
Boolean and `QF_BV` fragments, so full conformance cannot be claimed.

The lexer validates token categories and carries byte-based spans. Delimited
text and comments preserve non-ASCII bytes by default; `TextEncoding::utf8`
is an opt-in validation of UTF-8 scalar sequences, with no normalization and
byte-based columns. Bare tokens remain ASCII-only. The concrete parser is
fail-fast and returns no partial tree. `ErrorCategory` distinguishes lexical,
syntax, resource-limit, semantic and unsupported errors; legacy producers may
still report `unspecified`. `ast.hpp` retains typed syntax separately from
execution. `types.hpp` adds an independent per-instance typed-ID arena with
sort arity, exact signatures, scoped shadowing and stale-handle rejection;
neither `Session` nor `elaboration.hpp`'s Boolean normalizer uses it as their
declaration store. `elaboration.hpp` still normalizes scoped Boolean terms,
simultaneous `let` and nonrecursive Boolean definitions.

`solver.hpp` provides bounded DPLL with model validation and a separate
truth-table reference, plus opt-in `check_certified` refutations checked by
`certificate.hpp`'s independent CNF checker and a `BooleanTheoryPlugin`
contract that no solver invokes. `incremental_sat.hpp` adds bounded sufficient
(not minimal) assumption cores. There are no learned clauses, theory
propagation or DPLL(T) execution; a missing or exhausted certificate is never
a proof. `Session` keeps an incremental assertion stack and reuses active
Boolean encodings, not search state. Queries are gated individually by
`:produce-assertions`, `:produce-unsat-assumptions`, `:produce-models`,
`:produce-assignments`, `:produce-unsat-cores` and `:produce-proofs`;
`:interactive-mode` is recorded and reported but gates nothing; `:verbosity`
and `:random-seed` accept numerals and are reported by `get-option`.
`:produce-models` defaults to the standard `false`. `:error-behavior` reports
`continued-execution` for a standalone `Session` and `immediate-exit` for the
wire driver. The two output-channel options validate and report the standard
channel strings and reject redirection the library cannot own. Boolean
`get-model` emits typed `(define-fun ...)` forms, and
`get-unsat-assumptions` requires an immediately preceding
`check-sat-assuming`. `check-sat-assuming` accepts arbitrary Boolean terms,
not just propositional literals. `:named` annotations are peeled for
execution but kept by `get-assertions`; their labels drive `get-assignment`
and `get-unsat-core`. Both unsat sets are reduced by bounded deletion
rechecks to local minimality. `get-proof` emits a solver-specific CNF refutation for Boolean and QF_BV
UNSAT and only after an independent certificate check; a separately budgeted
exhaustion raises a categorized unsupported error. Unknown options and info
keywords raise categorized unsupported errors.

The QF_BV backend covers a checked subset of `Bool` and 1–64-bit terms: Core
connectives, `ite`, width-preserving fixed-size operations, `concat`, the
eight comparisons and the `extract`/`sign_extend`/`zero_extend`/`repeat`/
`rotate_*` indexed operators, with strict single-sort typing, simultaneous
`let` and theory-defined division by zero. For up to 16 referenced bits it
enumerates; above that, `bv_solver::check` bit-blasts into Boolean gates and
uses the bounded DPLL backend, validating witnesses against the source. The
extended `bv_solver` API accepts widths up to 128 bits with `Integer`
concrete values and multi-word bit-blasting; `Session` still declares 1–64-bit
bit-vectors and passes `min(64, max_variables)`, so script-level checks reach
bit-blasting too.
`define-fun`, quantifiers, the remaining indexed operators and other theories
are unsupported.

`lia_solver.hpp` is an explicitly bounded finite-box LIA decision procedure
with independent model and enumeration-certificate checkers. `ints.hpp`
translates `QF_LIA` conjunctions into it and `Session` reaches it through the
documented DPLL(T) boundary for that fragment only; shapes whose finite bounds
cannot be derived return `unknown`. Reals, arrays, FP, strings, datatype theory,
UF with arguments, quantifiers and unbounded `QF_LIA` remain unimplemented, so
`TheoryCapabilities` does not claim them and full conformance is not claimed. `Integer`, `Rational` and
`BitVector` remain concrete value layers. `SMTLIB2.xbind` describes the
optional C ABI in `smtlib2_c.h`, implemented by the single translation unit
`smtlib2_c.cpp`, and validates against the repository's `lxbind` schema.
`bindings/lua` contains the XBind-generated Lua binding and its test; XBind has
no Python emitter, so no Python binding is shipped. The stream driver emits wire errors, resumes at safe command
boundaries, and answers `:error-behavior` according to its policy.

The command/response surface is tracked in `CONFORMANCE.md`: every one of the
30 standard commands either executes under stated preconditions or returns a
categorized error, all eight standard info keywords are answered, and all
production options are recognized. The ledger marks D3, D5, D6, D10, D11, D12,
D13 and the xbind contract blocker as closed, and records D1, D2, D4 and D7 as
partially implemented rather than closed. Still open: Reals/arrays/datatypes/
FP/strings/quantifiers, unbounded `QF_LIA`, mutual recursion and datatype
theory, arbitrary-width bit-vectors above the extended 128-bit API, complete
logic validation, learned clauses/DPLL(T) beyond the single LIA plugin, Core
overloads and hash-consing in the typed arena, and non-Lua generated bindings.
Full SMT-LIB 2.6 conformance is not claimed. Each deviation is stated
precisely in `CONFORMANCE.md` and `README.md`.

The umbrella can be compiled as a C++17 CLI (`SMTLIB2_CLI`) or stream REPL
(`SMTLIB2_REPL`); set one flag in one translation unit only. Both use the
reviewed Firestone OptParser extraction; the interactive directives use
LibDSL Directives. Preserve the macro-free include path and clean-install
consumer tests. Do not describe this extraction as a whole-LibDSL bundle.

## Implementation sequence

1. Document deviations from SMT-LIB 2.6. Extend the
   lexer for every token category and valid character, including numerals,
   decimals, bit-vector literals, keywords, strings and quoted symbols. Test
   boundary lengths, comments, malformed input, diagnostics and byte offsets.
2. Implement syntax variants for commands, sorted terms, constants, attributes,
   qualified/indexed identifiers, sorts, function declarations, annotations,
   `let`, quantifiers and recursive definitions. Distinguish syntax errors,
   semantic errors and unsupported features; parse and print round-trip suites.
3. Build elaboration and type checking: canonical symbol identity, scope and
   shadowing, simultaneous `let`, sort arity, overloaded/indexed operators,
   logic selection and defined functions. Use immutable term IDs and a scoped
   symbol environment; do not expose stale references after pop/reset.
4. Implement command processing per the pinned standard: options, `set-info`,
   declarations/definitions, incremental stack, global declarations, all reset
   behavior, check-sat-assuming, model/value/core/proof queries, errors and
   exit. Check all preconditions before committing state. Replace provisional
   response strings with typed responses and standard rendering; test failed
   command atomicity and previous-result invalidation. Make solver/model/proof
   production options meaningful.
5. Implement a real incremental SAT backend and CNF/Tseitin transformation.
   Preserve the reference Boolean enumerator for small differential tests.
   Add SAT model evaluation and checkable UNSAT proof or certificate support.
   Introduce DPLL(T) and a precise theory plugin interface with explanations,
   backtracking, model construction and explicit incompleteness.
6. Progress incrementally through equality/uninterpreted functions, exact
   integers/rationals and linear arithmetic, bit-vectors, arrays, datatypes,
   floating point, strings, and quantifiers. Define supported logic fragments
   and solver completeness individually; finite-width bit-vectors require
   rigorous width, division-by-zero and signedness semantics. Firestone BigInt
   is available but is not itself a theory solver. Avoid host floating point
   for exact real semantics. Never conflate unspecified and undefined values.
7. Add a high-level C++ API for building typed terms and scripts, a safe
   extension surface, optional serialization, and an optional protocol driver.
   Generated bindings are produced by the XBind tool from the existing
   contract; do not imply they are shipped in this component. Ensure builds have no
   hidden nonstandard includes or generated build-time prerequisites.
8. Add normative and adversarial suites, fuzz lexer/parser, verify bounded
   depth and memory, test malformed state transitions, model validation and
   cross-check supported fragments against independent solvers. Test standalone
   installation in a clean directory, multi-TU inclusion, multiple compilers,
   sanitizers, and generated snapshot reproducibility. Third-party solvers may
   be optional test oracles, never a runtime dependency.

## Build and regeneration

Run the commands in `README.md`, including CTest and the Amalgam8 snapshot
comparison. To intentionally update the generated snapshot, run Amalgam8 with
`--api --bundle --include-root <libstone-root>` on a temporary copy of
`amalgam8/Firestone.am8`, inspect the generated header and license, then replace
`include/smtlib2/generated_firestone.hpp`. Run all tests and a clean install
consumer test. Generated material must remain hermetic and reproducible.
The same target verifies `generated_frontend.hpp` via the development-only
`amalgam8/extract_frontend.py` generator. Review its selected source ranges,
C++17 substitutions and license bytes before updating either pinned hash.
