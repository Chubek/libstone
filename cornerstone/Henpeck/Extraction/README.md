# Constructive extraction

For general computational extraction, proof-directed synthesis, verified IR
transformation and language backends, see [ProofGen](ProofGen/README.md).

Extract.hpp consumes checked FSD1 or FHI1 terms, not HOL theorem handles or
solver verdicts. For a closed computational Sigma with a Nat first component,
natural_witness normalizes its first projection to a canonical numeral
and returns the original replayable certificate. verify independently
replays the certificate and compares the extracted witness, rejecting
counterfeit numeric results.

For a checked term of type Nat -> Nat, compute evaluates application to a
bounded numeral and produces an identity certificate equating the source
application with the computed numeral. The checker replays that equality;
an output is not admitted on the strength of the evaluator's success flag.
It supports both foundations with their separate artifact identities.
This is a proof-carrying bounded interpreter/extraction path, not native
code generation or a general verified erasure/compiler. General extraction
to arbitrary target languages must have separate translation evidence.

    namespace dt = Firestone::proof::dtt;
    auto f = dt::lam(dt::nat(),dt::succ(dt::var(0)));
    auto checked = dt::Checker().check(f,dt::pi(dt::nat(),dt::nat()));
    if (checked) {
        auto out = Henpeck::extraction::compute(*checked.checked,41);
        // out.value == 42; dt::check_serialized(out.equality_proof) succeeds.
    }

The computation verify overloads take the original checked function, input
and output object and compare the replayed identity claim with the exact
application and numeral. For FHI1 they also require the original signature.

## General checked normalization and application

`Normalize.hpp` accepts a checked FSD1/FHI1 term and a sequence of typed
dependent arguments. `normal_form_spine` additionally allows interleaving
arguments with `Projection::First` and `Projection::Second` on dependent
pairs. At each step, the current type is reduced to its Pi or Sigma shape.
Application at `Pi(x:A,B)` checks `a : A` and substitutes the original `a`
in `B`. The second projection at `Sigma(x:A,B)` substitutes `fst(p)` in `B`.
For example, to apply a checked function to `a` and take its result's second
component:

```cpp
using namespace Henpeck::extraction;
std::vector<Elimination> steps{a, Projection::Second};
auto result = normal_form_spine(checked_function, steps);
bool valid = verify_normal_form_spine(checked_function, steps, result);
```

After the steps, the evaluator normalizes the resulting term `e` and type
`T` to `v` and `N`, respectively. The checker must admit `v : N` and
`refl(N, v) : Id(N, e, v)` before `NormalForm` returns their two artifacts.
Verification independently replays both artifacts, checks that the value is
normal, and compares the identity type to the exact claim (including the
original, unreduced `e`). Substituting a different argument or projection
requires a different claim even if it computes the same value.

The C++ argument expressions are checked as syntax in the source foundation.
The CLI takes argument artifacts instead; it replays them in the source's
foundation and requires the exact source signature for FHI1. After the
source artifact, interleave argument artifacts with `--fst` and `--snd` in
the order the applications and projections should execute:

```sh
henpeck normalize --out normalized function.fsd argument.fsd
henpeck dtt normalized/value.fsd
henpeck dtt normalized/identity.fsd
henpeck normalize --out selected pair-containing-a-function.fsd --snd argument.fsd
```

Each production or replay operation uses a bounded step budget. The CLI
shares an input replay budget across all input artifacts and uses separate
budgets to generate and verify the result before writing either output.

| Feature | Status | Regression |
|---|---|---|
| Named indexed and mutual cases, including binder shorthand | IMPLEMENTED | `henpeck.dependent`, `henpeck.inductive` |
| Dependent application and Sigma projection with exact equality evidence | IMPLEMENTED | `henpeck.normal_form`, `henpeck.cli` |
| Computational erasure and proof-checked restricted native compilation | Supported profiles in [ProofGen](ProofGen/README.md) | `henpeck.proofgen.*` |
| Mechanized checker metatheory | NOT IMPLEMENTED | — |

The trusted replay code is the FSD1 reader/checker in LibProof and, for
inductive terms, the HIS1 admission and FHI1 checker in `Inductives/`.
No format or version changes are needed. Reproduce the focused tests:

```sh
cmake -S cornerstone/Henpeck -B /tmp/opencode/henpeck-dependent -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/opencode/henpeck-dependent --target \
  hp_test_dependent hp_test_inductive hp_test_normal_form hp_test_malformed hp_algorithm_induction henpeck
ctest --test-dir /tmp/opencode/henpeck-dependent --output-on-failure \
  -R '^henpeck\.(dependent|inductive|normal_form|cli|malformed|algorithm\.induction)$'
```
