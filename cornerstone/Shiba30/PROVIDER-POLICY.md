# Versioned providers and trust policy

Provider descriptors carry a version (currently SH_PROVIDER_ABI_VERSION),
required build capabilities, and required permission mask. Registering an
incompatible provider fails before installation. Profile resolution checks
required capabilities and the profile's inherited permissions. The invocation's
policy also narrows that plan before any service installer runs.

The native API is in shiba30_policy.h. A trusted context preserves the legacy
defaults, but sh_restricted_policy() disables script execution, dynamic native
plugins, external parser transport, and filesystem imports. The model's
input_bytes, tree_nodes and output_bytes fields are positive ceilings capped
by the core defaults; each tree has its own node budget. Set policy before
installing any provider.

    auto p = sh_restricted_policy();
    p.input_bytes = 16384;
    p.tree_nodes = 1024;
    p.output_bytes = 65536;
    sh_set_policy(ctx, &p);

C ABI policy changes can narrow a context's permissions and resource ceilings,
not widen them. A C++ profile may declare a policy; inherited policies intersect
rather than allowing a child to expand authority. An invocation's options
intersect the profile policy again. The manifest supports schema version and
provider capability declarations so compatibility failures are explicit.

Resource and policy checks protect core-owned source snapshots, node
publication, callback writes, serialized output and external parser transport.
Tria applies the context's narrowed node and text ceilings during tree
projection as well as at publication. Its grammar compiler and parser are
trusted in-process components; these ceilings do not bound their internal
allocations or provide a parsing time limit.
Native C23 preprocessing disallows filesystem lookup under restricted policy;
explicitly installed host resource callbacks remain trusted. Scripts,
external processes and loaded native libraries may have independent effects.
None of these checks make untrusted native code, arbitrary installers, custom
callbacks, or subprocesses safe to execute in-process. Use OS isolation for
untrusted extensions. The policy does not constrain a host application writing
a file via an explicitly selected sink; do not allow untrusted input to choose
host paths.

The regular regression suite includes a deterministic parser mutation smoke
test. For instrumented coverage-guided fuzzing:

    CC=clang CXX=clang++ cmake -S cornerstone/Shiba30 -B build/shiba-fuzz \
      -DSHIBA30_BUILD_FUZZERS=ON -DSHIBA30_BUILD_TESTS=OFF \
      -DSHIBA30_ENABLE_LUA=OFF -DSHIBA30_ENABLE_TCL=OFF \
      -DSHIBA30_ENABLE_NATIVE_PLUGINS=OFF -DSHIBA30_ENABLE_EXTERNAL_PARSERS=OFF \
      -DCMAKE_C_FLAGS=-fsanitize=address,undefined \
      -DCMAKE_CXX_FLAGS=-fsanitize=address,undefined
    cmake --build build/shiba-fuzz --target shiba30_fuzz_frontend
    build/shiba-fuzz/shiba30_fuzz_frontend -runs=10000 -max_len=4096

Only the fuzz executable receives the libFuzzer driver; sanitizer flags on
the C/C++ compilation instrumentation above cover the engine and adapters.
