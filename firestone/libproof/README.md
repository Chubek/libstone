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
