# LibProof

Shared proof infrastructure for Henpeck, Firestone and other Libstone
consumers. Start with [the SDK and foundation manual](../docs/Proof.md).

```sh
cmake -S firestone/libproof -B build/proof
cmake --build build/proof --parallel
ctest --test-dir build/proof --output-on-failure
```

Include `<libproof/LibProof.hpp>` and link `Firestone::proof`.
`hencheck` independently replays the versioned proof artifacts. The optional
`Firestone::proof_c` shared library provides a C11-compatible opaque result API.

### Signed integer linear certificate extension

The `Linear` rule accepts negative integer order predicates as exact
complementary halfspaces: not(a ≤ b) is b < a, and not(a < b) is b ≤ a.
For an Int equality conclusion the weights are two consecutive complete
nonnegative combinations, proving the two opposite ≤ judgments; both must
independently cancel all variable coefficients and yield a positive constant.
Older positive-affine FSP1 payloads retain exactly their prior meaning.
A checker predating this extension rejects the newly supported judgments.
No arbitrary disequality is projected into one halfspace, and no new axiom
or unverified SAT/SMT solver is used. Fourier–Motzkin remains a bounded
relaxation; failure is not a satisfiability proof.
