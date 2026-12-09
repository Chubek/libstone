# SMTLIB2 completion matrix for Firestone LibSynth

This matrix tracks the checked-arithmetic integration, not full SMT-LIB 2.6
conformance. See [CONFORMANCE.md](CONFORMANCE.md) for the standard profile and
open deviations, and [AGENTS.md](AGENTS.md) for implementation boundaries.

The original matrix targeted LibSynth's built-in checked-integer query emitter
and default solver overloads. Current LibSynth takes caller-owned queries and an
explicit transport. The [frozen corpus](tests/libsynth_corpus.md) preserves the
last built-in emitter's exact bytes as regression input for both `Session` and
LibSynth's in-process `SessionTransport`. Passing it does not establish that
arbitrary caller queries are decidable or verified.

| Phase | Status | Closure evidence or remaining work |
| --- | --- | --- |
| P0 — Consumer contract | Closed for the frozen dialect | Twelve reproducible scripts cover `x+1`, `x*x`, guarded `ite`, short-circuit `and`/`or`, signed comparisons, and model variants. Headstone checks the source assertions; the LibSynth adapter test runs the same scripts through an explicit transport and checks ordered bindings, status-only UNSAT, and no model after `unknown`. The old default overloads are superseded, not restored. |
| P1 — Decide generated `QF_BV` arithmetic | Closed for the corpus | All twelve scripts decide under the stated budget: ten SAT and two UNSAT. Wide BV emits shared CNF and runs deterministic CDCL. The former 65,535-ID ceiling is replaced by a configurable gate limit; source depth and CNF limits reach the backend. Shared circuits, carry-save multiplication and square symmetry reduce cost without a special-purpose checked-arithmetic solver. |
| P2 — Complete model and proof evidence | Closed for the corpus; general translation verification remains open | SAT models are replayed against all original assertions. Both UNSAT fixtures have independently checked CNF refutations and an exhaustive source check over their single Boolean input. A typed `Session` diagnostic shares the wire reason for `unknown`. ODR tests compare representative model, proof and unknown responses across translation units; each corpus case is also repeated within one translation unit. |
| P3 — Keep the embedding hermetic | Tested; full sanitizer matrix not claimed | C++17 multi-TU ODR and relocated installed-consumer tests are registered. The consumer checks exported includes and links and runs with an empty `PATH`. Focused LibSynth uses no external solver binary. Clang sanitizer and parser-fuzz evidence is scoped to the targets and snapshots actually exercised. |
| P4 — Bring bounded SyGuS into scope | Implemented via a separate C++17 API | `smtlib2::sygus::solve` accepts one explicit SyGuS 2.1 grammar in `BV`, `LIA`, or `NIA`. It enumerates grammar members and replays all examples, including the frozen checked and mathematical LibSynth scripts. Bounded universal Bool/BV replay is exhaustive; universal Int, richer commands, and full SyGuS conformance remain open. The relocated consumer runs SyGuS without an external tool. SMT-LIB `Session` still rejects SyGuS; `check-sat` is not `check-synth`. |

## Budget and evidence

The corpus uses 256 referenced bits, 10,000,000 structural work units,
width at most 4,096, and default `SatLimits`: 262,144 gates, 262,144 CNF
variables, 2,097,152 CNF literals, and configured depth 512 (the BV tape
also has a 256-level expression guard). The policy is structural; it has no
wall-clock cancellation. See the [corpus record](tests/libsynth_corpus.md)
for generation instructions, replay procedure, exact negative-control replies,
and comparisons with the old backend.

| Unpinned overflow query | Result | Signed witness | Measured work | Gates |
| --- | --- | ---: | ---: | ---: |
| `x+1` | SAT | `INT64_MAX` | 9,255 | 128 |
| `x*x` | SAT | `INT64_MIN` | 585,432 | 14,050 |

Construction, search or proof exhaustion must not become a definitive result.
`Session::last_unknown_diagnostic()` distinguishes resource exhaustion,
unsupported fragments, incomplete search, and failed witness validation. It
identifies the exhausted budget when the backend can determine it; opaque
backend failures can still leave the specific limit unspecified. Malformed or
unsupported commands can instead raise categorized errors. The wire
`:reason-unknown` reply and the C++ diagnostic use the same reason.

When strict `Session` is asked to produce proofs, an unavailable checked
refutation yields `unknown` before UNSAT mode. The low-level certified API
can also return a solver verdict with an empty optional certificate; that
verdict is not proof evidence.

The CNF checker validates the clauses given to it; it does not independently
verify general source-to-CNF lowering. The exhaustive source check supplies
independent evidence for the two corpus UNSAT scripts only. A bare UNSAT
transport reply remains a solver claim in LibSynth, not a checked certificate.
D1, D7, and D19 in [CONFORMANCE.md](CONFORMANCE.md#6-deviation-ledger) remain
open. No sampled comparison with an external solver constitutes a proof.

## Verification workflow

The SyGuS pass ran 31/31 standalone GCC tests (including the relocated
consumer) and 18/18 focused LibSynth tests. Both the standalone SyGuS suite
and LibSynth SyGuS wire test passed under Clang ASan/UBSan. The preceding
checked-arithmetic pass separately ran 8/8 targeted sanitizer tests and
50,000 parser-fuzz iterations with seed 17; that was not a full sanitizer
run or a fuzz run of the new SyGuS parser.

```sh
cmake -S headstone/SMTLIB2 -B build/smtlib2-close -DCMAKE_BUILD_TYPE=Debug
cmake --build build/smtlib2-close --parallel 2
ctest --test-dir build/smtlib2-close --output-on-failure --no-tests=error

cmake -S . -B build/libsynth-close -DCMAKE_BUILD_TYPE=Release \
  -DLIBSTONE_BUILD_COMPONENTS=OFF -DLIBSTONE_BUILD_FIRESTONE=ON \
  -DLIBSTONE_BUILD_TESTS=OFF -DLIBSTONE_BUILD_TOOLS=OFF \
  -DFIRESTONE_BUILD_SYNTH_TESTS=ON
cmake --build build/libsynth-close --parallel 2
ctest --test-dir build/libsynth-close -R '^firestone\.synth\.' \
  --output-on-failure --no-tests=error
```

The first suite includes `smtlib2_installed_consumer` on supported hosts with
Python. The relocated `Firestone::synth` consumer is exercised by
[`firestone/tests/install.cmake`](../../firestone/tests/install.cmake).
External solvers are optional differential test oracles, not runtime
dependencies. After a solver change, rerun the standalone and focused suites,
the relocated consumers, and the Clang sanitizer and parser-fuzz checks.
