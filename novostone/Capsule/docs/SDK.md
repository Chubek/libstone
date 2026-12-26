# Embedding Capsule

Install via CMake or Make. CMake consumers use:

```cmake
find_package(Capsule CONFIG REQUIRED)
target_link_libraries(my_compiler PRIVATE Capsule::Capsule)
```

Example using the actual shipped adapter:

```cpp
#include <capsule/reference.hpp>
#include <iostream>
int main() {
    capsule::Store cas("capsule-cache");
    // In production put the actual compiler executable, library or pinned
    // toolchain descriptor (and its dependency closure) in the store.
    auto host = cas.put("explicit development host identity");
    auto recipe = capsule::reference::recipe(cas,
        "rpn1 32 1 x0 2 3 add mul", host);
    auto registry = capsule::reference::registry(cas, host);
    auto result = capsule::run(cas, registry, recipe);
    auto id = capsule::save(cas, result.manifest);
    capsule::RevisionGate gate(recipe);
    // Publish only after independent checks; gate also checks revision/key.
    if (!capsule::replay(cas, registry, id).matched ||
        !gate.publish(result.manifest)) return 1;
    std::cout << capsule::inspect(result.manifest);
}
```

For another dialect:

1. Define canonical bytes for source and IR, imported semantic summaries,
   target features, dependency identities and the observable semantic model.
   Use `Store::put` and reference SHA-256 strings in `Recipe`. Select a compiler
   artifact identity and instantiate `Registry` with it. Set an optional
   `set_recipe_checker` to validate the initial source/IR/target relation
   before any stage (the reference adapter does this); generic Capsule cannot
   infer a faithful lowering. If an IR-only capsule has no proven source
   correspondence, describe that explicitly in its semantic-model artifact.
2. Register each `Component{name,version,implementation_hash}` with an actual
   `Pass` and separately registered `Validator`; optional `Guard` observes a
   declared assumption before transformation. The artifact digest is a host
   attestation; a callback's C++ function identity cannot be inferred by
   hashing its name. In the CLI built-in profile descriptors plus the actual
   executable hash jointly bind the implementation. Do not register remote
   untrusted pointers or execute bundle data.
3. Describe pass pipeline order and declared read capabilities in `Stage`.
   Native callbacks consume explicit resource data only from the `Context`:
   `input`, `environment`, `target`, `semantics`, deterministic `random`, and
   `tick`/`account` for work/bytes. Capability and budget failures latch even
   when a callback catches an exception. Native callbacks are trusted and
   must meter computation; a broker cannot prevent arbitrary native syscalls,
   unbounded native loops, allocations or malicious validation claims. Keep
   external untrusted workers out of this registry unless isolated by a
   separately verified policy. Do not put secret environment values in a
   public capsule.
4. A validator receives prior IR and candidate IR; return `Validation`
   with a scoped verdict, number of checked cases and concrete evidence
   bytes. It can adapt Firestone IR verification, LibProof certificate
   checking or a domain SMT solver, with accurately recorded semantics and
   bounds. Unknown, test-only and refuted candidates retain the prior IR by
   default. `allow_bounded` does not permit sampled tests.
5. `run` returns `Execution` with canonical `Manifest` plus noncanonical
   measurement records. Call `save`, `verify`, `inspect`, `diff`, `pack`,
   `unpack`, `replay` as needed. Verify imported evidence by local replay,
   not by interpreting its claimed verdict as authorization. `Cache` is a
   thread-safe in-memory recipe-to-manifest index: a hit checks integrity and
   recipe equality, not semantic trust. Replay before publishing. Any
   changed declared input, target, profile epoch, assumption, budget,
   environment, component or revision conservatively misses cache.
6. Track monotonic revisions with `RevisionGate(recipe)` / `advance(recipe)`.
   Publication requires the matching revision AND expected recipe hash. The
    revision-only overload binds the recipe of the first successful
    publication for that revision. Use the recipe overload when the expected
    recipe is known before publication. Validate/replay before publication:
    the gate checks revision and recipe identity. Registry registrations are completed
   before concurrent runs; concurrent immutable store insertion is supported.

The SDK is intended as a transport and decision layer for arbitrary IR bytes,
not a replacement for their semantics, reference interpreter, proof checker
or native backend. Candidate IR/output artifacts of future dialects can be
ordinary bytes; their legal transformations must be validated by trusted
model-specific adapters.
