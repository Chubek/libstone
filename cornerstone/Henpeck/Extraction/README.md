# Constructive extraction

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
dependent arguments, infers the resulting application type, normalizes it
and the value, then checks the normal form and its identity with the original
application. `NormalForm` carries a value artifact and a separate equality
artifact. `verify_normal_form` replays both against the exact source,
arguments, inferred normalized result type and FHI1 signature. It applies
to checked constructor values, dependent products/sums and functions, not
just Nat-to-Nat computations.

    henpeck normalize --out normalized function.fsd argument.fsd
    henpeck dtt normalized/value.fsd
    henpeck dtt normalized/identity.fsd

FHI1 arguments must use the exact same signature as the source. This remains
proof-carrying normalization, not native compilation or arbitrary extraction
of classical existence proofs.
