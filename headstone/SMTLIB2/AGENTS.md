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
  The BigInt snapshot and `firestone/libbignum/BigInt.hpp` share the
  `FIRESTONE_LIBBIGNUM_BIGINT_HPP` guard. Keep their definitions identical;
  Henpeck tests both include orders and links both in separate translation units.
- Do not silently produce `sat` or `unsat` for unsupported features. `unknown`
  must remain distinct from errors, and SAT answers require a model consistent
  with all assertions. Resource exhaustion, unsupported theory combinations,
  and incomplete proof searches must never masquerade as `unsat`.
- Preserve C++17 compatibility, header-only ODR safety across translation
  units, per-session ownership, deterministic results, and useful source spans.
  Do not create global mutable solver state. Validate before mutating a command.

## SyGuS boundary

The opt-in `<smtlib2/sygus.hpp>` API parses a separate single-target SyGuS 2.1
subset and enumerates its explicitly typed grammar. A candidate is a solution
only after source replay of all constraints. Ground Bool, BV and bounded
exact Int evaluation do not use the SAT backend as evidence; universal
Bool/BV uses exhaustive finite valuations, not a sampled test. Never report
`infeasible` from a truncated search or return a candidate after `unknown`.
Keep SyGuS commands out of SMT-LIB `Session` and preserve default linear
arithmetic behavior there.

## Present behavior and known gaps

SMT-LIB 2.6 is the target specification for syntax and protocol, specifically
the 2024-09-20 release. This is a compatibility target, not a conformance
claim; see `CONFORMANCE.md` for the normative basis and the authoritative
command, option and deviation matrix and `README.md` for the supported subset.
The C++17 header-only foundation covers bounded Boolean and `QF_BV` fragments
and a subset of `QF_LIA` conjunctions.
`Session` resolves scoped `define-sort` aliases, including parameter projections,
in signatures across the supported logics. Strict function-body validation uses
constructor applications and exact BV widths independent of solver execution.
In `QF_BV`, an `(as identifier sort)`
qualifier checks the actual result sort before execution. An alias cannot
enable a sort outside the selected fragment.

The lexer validates token categories and carries byte-based spans. Delimited
text and comments preserve non-ASCII bytes by default; `TextEncoding::utf8`
is an opt-in validation of UTF-8 scalar sequences, with no normalization and
byte-based columns. Bare tokens remain ASCII-only. The concrete parser is
fail-fast and returns no partial tree. `ErrorCategory` distinguishes lexical,
syntax, resource-limit, semantic and unsupported errors; legacy producers may
still report `unspecified`. `ast.hpp` retains typed syntax separately from
execution. `SyntaxMode::smtlib26` checks the pinned grammar in `parse_script`,
including predefined option forms and propositional-literal assumption shapes;
name resolution and sort checking are separate. `types.hpp` adds an independent per-instance typed-ID arena with
sort arity, exact signatures, scoped shadowing and stale-handle rejection;
neither `Session` nor `elaboration.hpp`'s Boolean normalizer uses it as their
declaration store. `elaboration.hpp` still normalizes scoped Boolean terms,
simultaneous `let` and nonrecursive Boolean definitions. Documented extensions
(not standard SMT-LIB 2.6 forms) accept an empty binding list and zero/one-
argument `and`/`or`/`xor`/`distinct` identity applications in the Boolean
fragment only; the QF_BV tape keeps standard arities. `=`/`=>` require at
least two arguments.

`solver.hpp` provides bounded DPLL with model validation and a separate
truth-table reference, plus opt-in `check_certified` refutations checked by
`certificate.hpp`'s independent CNF checker and a `BooleanTheoryPlugin`
contract not invoked by the legacy `BoolSolver`. `incremental_sat.hpp` adds
bounded sufficient (not minimal) assumption cores. The legacy Boolean path
has no learned clauses or theory propagation; the separate CDCL and theory
plugin APIs are described below. A missing or exhausted certificate is never
a proof. `Session` keeps an incremental assertion stack and reuses active
Boolean encodings, not search state. Queries are gated individually by
`:produce-assertions`, `:produce-unsat-assumptions`, `:produce-models`,
`:produce-assignments`, `:produce-unsat-cores` and `:produce-proofs`.
All seven standard info flags are answered, including
`:assertion-stack-levels`; `:all-statistics` reports the assertion count in
sat mode (including `unknown`) and unsat mode, and
the implementation-specific `:smt-lib-version`/`:status` answers are retained.
`:interactive-mode` aliases `:produce-assertions`. Mode:start
options (`:produce-*`, `:global-declarations`, `:interactive-mode`,
`:random-seed`) are gated by start mode; `:verbosity` and `:random-seed` accept
numerals and are reported by `get-option`; `:reproducible-resource-limit` is
unsupported but `get-option` reports its default `0`.
`:produce-models` defaults to the standard `false`; `:print-success` defaults
to `false` in the 2024-09-20 release (the 2021-05-12 release used `true`).
`:error-behavior` reports `continued-execution` for a standalone `Session`
and for the wire driver's continuation policy; other policies report
`immediate-exit`. The two output-channel options allow append-mode paths in
strict sessions. Use `FileOutputPolicy::streams_only` for strict syntax without
filesystem access. Compatibility sessions remain streams-only unless enabled.
Continuation drops a rejected frame using the same lexical states as the live
reader; it never dispatches commands inside a rejected frame. Deep QF_LIA
assertions in the flat reader are sort-checked, scoped and counted but not
solved; they cannot contribute evidence for either `sat` or `unsat`.
Boolean `get-model` renders user-declared constants; its payload also exposes
normalized nonrecursive definitions. Model queries after `unknown` can
return an interpretation that need not satisfy the assertions.
`get-unsat-assumptions` can return the empty list after `check-sat`;
`get-proof` and `get-unsat-core` require a check with no assumptions.
In compatibility mode `check-sat-assuming` accepts arbitrary Boolean terms;
strict sessions require `symbol`/`(not symbol)` propositional literals.
`:named` annotations in assertions, nonrecursive definitions and
compatible query arguments introduce scoped nullary definitions. They require closed well-sorted terms
and fresh names. Assertion spellings are kept by `get-assertions`; their
labels drive `get-assignment` and `get-unsat-core`. `QF_LIA` and `ALL` share
sorted scalar terms for assertions, definitions and queries. `ALL` selects
the combined Bool/Int/BV signature. A mixed SAT witness must pass evaluation
of all source constraints under one assignment. Both unsat sets are reduced by bounded deletion
rechecks, with no minimality guarantee on exhaustion. `get-proof` emits a solver-specific CNF refutation for Boolean and QF_BV
UNSAT and only after an independent certificate check; a separately budgeted
exhaustion in strict mode yields `unknown` before entering unsat mode. Unknown options, info
keywords and unimplemented inline-definition contexts raise categorized
unsupported errors in `Session` and produce `unsupported` on the wire.

The QF_BV backend covers a checked subset of `Bool` and 1–4096-bit terms: Core
connectives, `ite`, width-preserving fixed-size operations, `bvcomp` (a
width-1 BV result), `concat`, the
eight comparisons and the `extract`/`sign_extend`/`zero_extend`/`repeat`/
`rotate_*` indexed operators, with strict single-sort typing, simultaneous
`let`, nonrecursive Bool/BV `define-fun` and theory-defined division by zero.
Strict `(_ bvN w)` requires a numeral that fits in `w` bits; compatibility
and standalone BV APIs use `N mod 2^w`. `#b` and `#x` keep their exact digit-count
width. `bv2nat` and `(_ int2bv w)` stay unsupported because they return or
take `Int`, while this QF_BV tape admits only `Bool` and `BitVec`; the separate
bounded QF_LIA fragment is not composed with QF_BV. For up to 16 referenced bits it
enumerates; above that, `bv_solver::check` emits shared CNF and runs bounded,
deterministic CDCL. The work, gate, CNF-variable, CNF-literal and depth
limits remain explicit; witnesses are replayed against the source. The
separate proof checker checks the encoded CNF, not the translation. A current
`unknown` has a typed diagnostic and a matching `:reason-unknown` reply. The
legacy extended API accepts widths up to 128; `Session` uses the arbitrary-width
API up to 4096 bits and caps referenced input bits by `max_variables`.
QF_BV recursion, quantifiers, the remaining indexed operators and other
theories are unsupported.

`lia_solver.hpp` is an explicitly bounded finite-box LIA decision procedure
with independent model and enumeration-certificate checkers. `ints.hpp`
translates `QF_LIA` conjunctions into it and `Session` reaches it through the
documented DPLL(T) boundary for that fragment only. It accepts signed numeral
coefficients, pairwise integer disequalities and negations that lower to a
conjunction. It derives finite bounds from single-variable comparisons.
Guessing an unbounded coordinate can yield a
validated SAT witness; exhausting that guessed box only yields UNSAT if the
inferred bounds already contradict each other.

`Session` also splits top-level `or` assertions in `QF_LIA`/`ALL` to seek
SAT witnesses, replaying the original source terms. This fallback is limited
to `min(max_work, 64)` generated branch-tree nodes, with each branch using its
own existing solver budget. Exhaustion and all-unsat branches yield `unknown`,
not a combined proof; nested unsupported combinations remain incomplete.
There can be at most 63 branch solves in addition to the initial solve and
up to 63 pending source-term copies; neither total work nor allocated bytes
are bounded by `max_work` across branches. See README for embedding guidance.

A second layer of **standalone, opt-in** decision procedures now exists for
theories `Session` does not reach. These headers are NOT in the umbrella and
are NOT wired into `check-sat`; include each explicitly. Each is C++17
header-only, ODR-safe, deterministic, per-instance, uses exact `Integer`/
`Rational` (no host floating point), pairs every `sat`/`unsat` with an
independent model/certificate checker, decides one honestly bounded decidable
fragment, and returns `unknown` (never a fabricated answer) outside it:
`reals.hpp` (`smtlib2::lra`, QF_LRA Fourier–Motzkin + Farkas),
`unbounded_lia.hpp` (`smtlib2::ulira`, unbounded QF_LIA branch-and-bound),
`arrays.hpp` (`smtlib2::arrays`, ground QF_AX + extensionality),
`strings.hpp` (`smtlib2::strings`, bounded word equations),
`fp.hpp` (`smtlib2::fp`, exact IEEE-754 value layer + bounded ground solving),
`datatypes.hpp` (`smtlib2::datatypes`, mutually recursive constructor theory),
`quantifiers.hpp` (`smtlib2::quant`, sound finite-domain instantiation).
Additive core enhancements: `solver.hpp` adds `CDCLBoolSolver` (1-UIP learned
clauses), a generic `TheoryPluginRegistry`/DPLL(T) driver and
`check_certified_ex`; `logic.hpp` adds a 53-entry metadata catalog and honest
`validate_logic` (never reports a fully decided logic); `types.hpp` adds Core
overload/indexed resolution, hash-consing and binder scopes; `bv_solver.hpp`/
`bv_bitblast.hpp` add an arbitrary-width API (default 4096-bit cap). `Session`
uses this width-generic BV backend and the improved Boolean proof generator;
there is no general theory combination. Full conformance is not claimed. `Integer`, `Rational` and
`BitVector` remain concrete value layers. `SMTLIB2.xbind` describes the
optional C ABI in `smtlib2_c.h`, implemented by the single translation unit
`smtlib2_c.cpp`, and validates against the repository's `lxbind` schema.
`bindings/lua` contains the XBind-generated Lua binding and its test. XBind has
no Python emitter, so no generated Python binding is shipped; a hand-written
`ctypes` Python wrapper over the same C ABI is in `bindings/python`. The stream driver emits wire errors, resumes at safe command
boundaries, and answers `:error-behavior` according to its policy.

The standalone `solve_cnf_cdcl` entry point accepts exact signed-integer CNF
without translating assertions, validates all input and SAT witnesses, and can
return an addition-only candidate RUP refutation. Proof consumers are
responsible for replaying the trace against their own original CNF.

The command/response surface is tracked in `CONFORMANCE.md`: every one of the
30 standard commands either executes under stated preconditions or returns a
categorized error, all seven standard info flags are answered, and all
production options are recognized. The ledger marks D5, D6, D10, D11, D12,
D13 and the xbind contract blocker as closed, records D1, D2, D4 and D7 as
partially implemented rather than closed, and records D14–D19 as explicit
deviations. Each formerly "still open" theory/infrastructure gap now has a
standalone, independently-checked additive building block (see above), but
none of them is composed into `Session`'s DPLL(T) execution path. What remains
open is precisely that composition and the resulting end-to-end coverage:
multi-theory combination inside `check-sat`, a complete decision procedure for
every standard logic, script-level widths above 4096, execution of recursive
definitions with `:named` labels (validated in strict mode), and generated bindings from XBind
for targets other than Lua. Full SMT-LIB 2.6 conformance is not claimed. Each
deviation is stated precisely in `CONFORMANCE.md` and `README.md`.

The umbrella can be compiled as a C++17 CLI (`SMTLIB2_CLI`) or stream REPL
(`SMTLIB2_REPL`); set one flag in one translation unit only. Both use the
reviewed Firestone OptParser extraction; the interactive directives use
LibDSL Directives. Preserve the macro-free include path and clean-install
consumer tests. Do not describe either extraction as a whole-LibDSL bundle.

Satie's `include/DSLtk.hpp` is the source of truth for a second, DSL-toolkit
facility: seven composable CRTP mixins behind `DSL<Derived, Features...>`.
SMTLIB2 sources those facilities from `firestone/libdsl/LibDSL.hpp`, not from
satie. `amalgam8/extract_libdsl.py` produces `generated_libdsl.hpp`, a
reviewed, pinned-hash C++17 extraction of just the seven mixin ranges in the
distinct namespace `smtlib2::detail::firestone_dsl` (with the bundled MIT
notice); C++20-only subsystems and class-type NTTP string tags are omitted and
documented. `dsl.hpp` (included by the umbrella) composes the mixins into
`smtlib2::dsl::TermDSL`/`Cost` — a tagged Boolean-term DSL with a terminating,
sound canonicalization rewrite system, composable predicates, pattern dispatch,
width-literal parsing and fused numeric expressions. It is a building block,
NOT a solver, and changes no `Session`/`check-sat` path. Both generated headers
are reproduced by the opt-in `smtlib2_regenerate_firestone` CMake target, which
verifies them against pinned source hashes; `tests/gen_libdsl.cpp` and
`tests/dsl.cpp` cover them. Avoid duplicating or redefining Firestone
namespaces when mixing these generated bundles (`firestone_frontend` vs
`firestone_dsl`).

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
   A Lua binding generated from the XBind contract is checked into
   `bindings/lua`; other emitters are not shipped. Ensure builds have no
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
