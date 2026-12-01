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
conformance is **not** claimed: only bounded Boolean and `QF_BV` fragments are
decided.

```cpp
#include <smtlib2/smtlib2.hpp>
#include <iostream>

int main() {
    smtlib2::Session session;
    for (const auto& r : session.execute(
        "(declare-const p Bool) (assert (not p)) (check-sat) (get-model)"))
        std::cout << r.text << '\n';
}
```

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
uses retained source tokens, not edits to typed nodes.

The implementation deliberately accepts four concrete-syntax extensions that
SMT-LIB 2.6 does not. In the Boolean fragment only, zero-argument
`and`/`or`/`xor`/`distinct` applications denote their fold's identity and
`(let () t)` is legal; the QF_BV tape keeps the standard arities and binding
grammar. The typed/command layer also accepts `(! term)` with no attributes and
bare `(push)`/`(pop)` defaulting to 1. They are recorded in `CONFORMANCE.md`
and covered by regression tests; they are not claims of standard conformance.
By default, and under `QF_UF` or `ALL`, execution is limited to Boolean terms.
A declared logic is validated against the sorts and operators it admits;
`LogicMode::require_explicit` makes `set-logic` mandatory instead of optional.
`ALL` is treated as the union of the implemented fragments, not as full
SMT-LIB `ALL`.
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
forces `x` to `#b1111`. The fragment covers `Bool` and 1–64-bit sorts, the Core
connectives with their SMT-LIB arities and associativity, `ite`, and these
FixedSizeBitVectors operations: `bvnot`, `bvneg`, `bvand`, `bvor`, `bvxor`,
`bvadd`, `bvsub`, `bvmul`, `bvshl`, `bvlshr`, `bvashr`, `bvudiv`, `bvurem`,
`bvsdiv`, `bvsrem`, `bvsmod`, `bvcomp`, `concat`, the four unsigned and four
signed comparisons, and the indexed `extract`, `zero_extend`, `sign_extend`,
`repeat`, `rotate_left` and `rotate_right`. Constants may be written `#b…`,
`#x…` or `(_ bvN w)`. `(_ bvN w)` denotes `N mod 2^w`; leading zeros and
numerals at or above `2^w` are legal. `#b` and `#x` keep their exact
digit-count width, and a literal wider than 64 bits through `Session` (or 128
bits through the extended C++ API) is an `unsupported` error rather than a
truncated value. Each term is given one definite sort: mixed operand sorts are
rejected, no operand width is coerced, and an extension past 64 bits is an error
rather than a truncated value. Decimal-literal wrapping is the definition of
`(_ bvN w)`, not a width coercion. Division and remainder at a zero divisor follow the
theory's definitions, and signed comparisons use the two's-complement order.
Simultaneous `let` binds strictly typed Bool/BV expressions with lexical
shadowing, and nonrecursive `define-fun` with `Bool` and 1–64-bit BV parameters
is expanded into simultaneous lets. `bvcomp` requires equal-width BV operands
and returns a width-1 BV, not `Bool`. `bv2nat` and `(_ int2bv w)` remain
`unsupported`: they return or take `Int`, and the QF_BV tape admits only `Bool`
and `BitVec`. Quantifiers, recursion, the remaining indexed operators and every
other theory are unsupported. Use `get-model`, `get-value`, or the C++
`last_bv_result()` accessor; `last_result()` is Boolean-only.

For at most 16 referenced bits, `bv_solver::check` uses exhaustive
enumeration; above that it bit-blasts the type-checked tape into Boolean
gates and calls the bounded DPLL backend, validating every SAT witness
against the original terms. The C++ API accepts an explicit `max_bits` cap;
bit-blasting is bounded by the shared structural work budget and a 65 535-gate
limit, and the regression suite exercises up to 64 referenced bits.
`Session` passes `min(64, max_variables)` for script execution, so scripts
also reach the bit-blasted backend above 16 referenced bits. The extended
`bv_solver` API accepts widths up to 128 bits with `Integer` concrete values
and multi-word bit-blasting; `Session` still declares 1–64-bit bit-vectors. Any exhausted construction or
search budget gives `unknown`, never `unsat`.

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
and `get-assignment` needs only `:produce-assignments` and a current `sat`.
`:print-success` defaults to `false`; an enabling
`(set-option :print-success true)` emits its own `success`, commands with a
substantive response get no extra success, and `reset` restores `false`.
Mode:start options (`:produce-*`, `:global-declarations`,
`:interactive-mode`, `:random-seed`) must be set before `set-logic`, or before
the first check command in compatibility mode; `:verbosity`, the channel
options and `:print-success` can be set later. `:reproducible-resource-limit`
is unsupported: `get-option` reports the default `0` and `set-option` raises a
categorized error. `:global-declarations` keeps declarations across `pop` and
`reset-assertions`; without it, first-level declarations still survive
`reset-assertions` while declarations in popped levels do not.

All seven standard info flags are answered. `:assertion-stack-levels` reports
the current push/pop depth; `:all-statistics` returns `()` only after a `sat`
or `unsat` check; the implementation-specific `:smt-lib-version` and `:status`
answers are retained deliberately. Boolean `get-model` also emits
`(define-fun ...)` forms for declared Boolean definitions, with free constants
replaced by their model values so parameters cannot be captured;
`ModelResponse` carries them as typed payload. `get-unsat-assumptions`
requires the immediately preceding check to have been `check-sat-assuming`.
Both `get-unsat-assumptions` and `get-unsat-core` are reduced by bounded
deletion rechecks, so each returned set is locally minimal rather than
globally minimal. `get-assignment`, `get-unsat-core` and `get-proof` are
supported under `:produce-assignments`, `:produce-unsat-cores` and
`:produce-proofs`. `:named` annotations are expanded only in assertions,
must be closed well-sorted terms of any supported sort, use names fresh in the
current signature and unique among active named terms, and may be reused after
`pop`/`reset-assertions`; non-Bool named terms are skipped by
`get-assignment`. Named annotations in other command arguments are
categorized `unsupported`. `get-proof` emits a solver-specific CNF refutation
that is independently checked before it is returned, for Boolean and QF_BV
`unsat`. `:verbosity` and `:random-seed` accept numeral values and are
reported by `get-option`; unknown options, unknown info keywords and QF_BV
proof requests raise an `Error` with the `unsupported` category rather than
fabricating a response. A standalone `Session` reports `:error-behavior` as
`continued-execution` (a caller catches the error and may issue another
command); the wire driver reports `immediate-exit` because its framing and
resource errors terminate the stream. `:diagnostic-output-channel` and
`:regular-output-channel` accept the standard channel strings and reject
redirection to anything this library cannot own.

Input, nesting and delimited-text encoding limits are set via
`smtlib2::Limits`. Sessions own their state; mutating operations invalidate
the last result. Script execution is
sequential: successful earlier commands remain effective if a later command
fails. Quoted and unquoted spellings of the same symbol share an identity.
`ScriptBuilder` builds Boolean scripts and `run_protocol` executes commands
from a stream. By default the driver throws on errors. Pass
`ProtocolErrorPolicy::report_and_stop` or `report_and_continue` after the
input limits to emit SMT-LIB `(error "...")` responses. Continuation is
limited to non-resource errors at the end of fully framed commands. No
external solver is launched.

## Opt-in building blocks

These headers are additive building blocks; none of them adds a new SMT-LIB
command or integrates a new theory into `Session`.

- `<smtlib2/types.hpp>` (included by `elaboration.hpp`) provides
  `TypeEnvironment`: a per-instance arena of nominal sorts with explicit
  arity, exact function signatures, immutable typed application IDs, scoped
  shadowing, and rejection of handles from popped scopes, reset state,
  redeclarations or another arena. It is a building block, not the session's
  declaration store: Core overloads, indexed operators, binders, logic
  selection and hash-consing are not implemented.
- `<smtlib2/certificate.hpp>` (included by `solver.hpp`) provides
  `UnsatCertificate` and the iterative `check_unsat_certificate` checker. It
  validates the caller-supplied CNF and handles hostile or malformed input
  safely; it does not certify a source-to-CNF translation.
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
  logics.
- `<smtlib2/ints.hpp>` translates `QF_LIA` conjunctions into the finite-box
  `lia_solver` problem and is wired into `Session` through the documented
  DPLL(T) plugin boundary. It is a bounded conjunction fragment: shapes whose
  finite bounds cannot be derived from unit-coefficient constraints return
  `unknown`.

`SMTLIB2.xbind` describes the optional C ABI declared in
`<smtlib2/smtlib2_c.h>` and implemented by the single translation unit
`include/smtlib2/smtlib2_c.cpp`. C++ consumers never need it; a foreign
consumer compiles that one file and links it with the XBind-generated
bindings. The contract is validated against the repository's `lxbind`
schema. A Lua binding generated from this contract is checked into
`bindings/lua`; other emitters are not shipped.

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
support `-h`/`--help`; invalid arguments produce a diagnostic and exit 2.
The REPL keeps one session, accepts multiline commands and multiple commands
per line, and prompts on stderr (`--no-prompt` disables this). Type `:help`
or `:quit` between commands; `(exit)` and clean EOF also end the session.
A fully framed non-resource SMT error permits another REPL command; framing
and resource errors stop it. The REPL uses ordinary stream input, without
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
suite has 14 targets; `smtlib2_c_abi_tests` builds the optional C ABI, and
`smtlib2_installed_frontends` checks a clean install and a C11 compile of
`smtlib2_c.h`.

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
for the bounded `QF_LIA` conjunction fragment only; the generic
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
