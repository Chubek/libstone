# Capsule — Hermetic Compilation Capsules

Capsule is an embeddable C++20 decision-capture and replay library. It is not
a general C/C++ compiler or a build-system replacement. A capsule records
exactly **what a compiler knew, what it tried, why it accepted or rejected an
alternative, and what it published**. The project implements the proposed
Hermetic Compilation Capsules design against a small executable reference
semantics and exposes the same infrastructure for other Libstone consumers.

## Build

Prerequisites: POSIX/Linux, C11/C++20 compilers, Make (or CMake ≥ 3.20), Python 3
for tests. Uses `millstone/kernels/mulib-sha.h` and
`firestone/libir/Typed3AC.hpp` from the same checkout; no fetched dependency.

```sh
cd novostone/Capsule
make -j4 check
# or
cmake -S . -B build-cmake
cmake --build build-cmake --parallel
ctest --test-dir build-cmake --output-on-failure
```

Root build: `cmake -S . -B build -DLIBSTONE_BUILD_COMPONENTS=OFF
-DLIBSTONE_BUILD_CAPSULE=ON` from libstone root. Capsule is opt-in.

## Try it

```sh
CAP=build/capsule
ID=$($CAP compile store examples/affine.rpn --revision 1 --metrics capture.csv)
$CAP inspect store "$ID"
$CAP verify store "$ID"       # hash/structural integrity, NOT proof validity
$CAP replay store "$ID"       # rerun locally registered passes and validators
$CAP pack store "$ID" decision.hcap
OTHER=$($CAP unpack other-store decision.hcap)
$CAP replay other-store "$OTHER"
```

The reference language accepts `rpn1 WIDTH ARITY` (WIDTH=8 or 32, ARITY=0–8),
then whitespace-separated unsigned decimal constants, `x0`…`x7`, `add`,
`sub`, `mul`, and `#` line comments. It has pure total modular arithmetic.
`examples/affine.rpn` means `x0 * (2+3) + 0`. Capsule folds it to `x0 5 mul`
and independently normalizes both expressions to an affine polynomial modulo
2^32. The Firestone typed 3AC verifier checks types and defined-before-use.
The proof claim has that precise scope, not arbitrary language semantics.
The same pass combines constant additions and subtractions with modular
wraparound: [examples/offsets.rpn](examples/offsets.rpn) folds to `x0 2 add`
modulo 256. The validator still checks the rewritten expression before it
can be selected.

```sh
A=$($CAP compile store examples/nonlinear.rpn)
B=$($CAP compile store examples/nonlinear.rpn --allow-bounded)
$CAP diff store "$A" "$B"
```

By default only universal proofs or exact identity within the reference model
are accepted. Nonlinear u8 examples can be exhaustively tested over the
recorded finite signature (`--allow-bounded` explicitly accepts this scoped
verdict). Sampled u32 tests never justify acceptance. A failed guard, denied
capability, exhausted budget or inconclusive/refuted validator retains the
previous IR. Rejected candidates and their evidence remain inspectable.
`--profile EPOCH fold|retain` demonstrates pinned adaptive decisions;
`--seed N`, `--revision N`, and `--semantic` are also available. A profile
change or a different epoch changes the recipe identity. `get`/`put` expose
content objects; `eval STORE IR args...` interprets canonical reference IR.

## Architecture

```text
source / IR / target / toolchain / summaries / profile / assumptions
                     │ SHA-256 objects
                     ▼
              canonical Recipe ───────────► recipe identity (cache key)
                     │
              revision + guard + budget
                     │
     trusted pass ──► candidate ──► separately registered validator
                                      │
                            evidence + scope + verdict
                                      │
                              selected IR / fallback
                                      │
      immutable Manifest + object closure ─► verification / replay / diff / exchange

      measured compiler time and sizes ───► separate CSV keyed by manifest ID
```

- `capsule/capsule.hpp`: store, recipe/manifest codecs, component registry,
  capability broker, validation, replay, bundles, inspector, cache and
  revision publication gate.
- `capsule/reference.hpp`: runnable reference compiler and evaluator; use as a
  worked adapter for other compilers and IR dialects.
- `tools/main.cpp`: CLI. The binary hashes the running executable via
  `/proc/self/exe`.
  A different executable does not silently substitute for a pinned toolchain.
- `docs/FORMAT.md`, `docs/SDK.md`: wire format, trust boundary, and integration.

**Important boundary:** Capsule does not load or execute code from a bundle.
A local host must register the exact trusted implementations before replay.
The supplied reference pass is a bounded, pure in-process computation. SDK
native callbacks are trusted code; the broker restricts broker-mediated
reads, not arbitrary native syscalls. Running arbitrary third-party compiler
programs requires an external sandbox/worker adapter with an independently
established filesystem, process, clock and network policy. A digest is not a
signature or proof of a publisher's identity. `verify` only checks object
integrity and manifest structure; `replay` re-executes the registered validator.

## Evidence and experiment

```sh
python3 tests/bench.py build/capsule 7
```

The script compares affine and deliberately unfavorable nonlinear examples,
retained versus optimized profiles, perturbs locale/timezone/thread environment,
reports distinct identities, and reports whole-capture and pass-time
min/median/max or median distributions and artifact size. These are compiler
capture measurements; not a claim about program speed, energy, or universal
correctness. Program outcomes in this baseline are exact/finite/sample evaluator
observations. Timings are intentionally excluded from canonical identities.

## Integration status

A complete usable reference profile and general embeddable transport/runner
are implemented. Other Libstone IRs can register deterministic serializers,
passes, validators (including Firestone proof/SMT adapters) and output emitters;
no claim is made that every existing compiler is already integrated. A host
provides the actual toolchain/target identity and initial IR/source binding.
The reference adapter checks source-to-IR correspondence. Real language
exception, memory, floating-point, concurrency, FFI and ABI semantics must be
explicitly modeled before such claims are admitted. See the [SDK guide](docs/SDK.md).
