# SequentIR SDK

## C++ serialization and evaluation

`parse(string)` and `deserialize(istream)` return a verified `Program`;
`serialize(program)` verifies before producing version-1 text. They throw
on invalid input or an invalid program. Formatting removes comments and
standardizes whitespace, but retains literal spelling. Parsing and
serialization both reject text larger than 8 MiB; see
[Semantics](spec/Semantics.md) for the exact limit and grammar.

`sequentir/serialization.hpp` also provides `serialize_binary` and
`deserialize_binary`. The version-1 envelope contains the `SQIR` magic, an
eight-byte big-endian payload length and canonical text. The complete envelope
and its text payload are bounded independently; see the header for limits.
The same header provides `serialize_json` and `deserialize_json` for
[structural JSON v1](spec/serialization.md). `analyze_control_flow` in
`sequentir/analysis.hpp` returns the scalar control-flow graph, reachability,
and immediate dominators.

`evaluate(program, function, arguments, fuel, foreign)` verifies first, then
executes using u32 values. Fuel defaults to one million and is shared by
recursive calls; each join entry and cut costs one unit. The optional foreign
callback receives the external declaration and its argument values. It is
required if execution reaches an external call. Bool arguments and results
must be 0 or 1. This is an interpreter, not a sandbox for callbacks.

The [higher-order calculus](spec/Calculus.md) has a separate C++ AST and
steppable interpreter in `sequentir/calculus.hpp`. Use `calculus::verify`,
`calculus::evaluate`, or `calculus::Machine` to work with typed cuts and
select the evaluation strategy.
To compile an unrestricted call-by-value calculus program with a scalar
result, call `calculus::compile_source` in `sequentir/calculus_backend.hpp`;
see the [higher-order backend specification](spec/CalculusBackends.md).
The [System F frontend](spec/Polymorphism.md) adds explicit universal and
existential types and elaborates closed, first-order observations to verified
calculus commands.

The standalone regression below tests the serialization and evaluator APIs
without CMake or the optional adapters, from the repository root:

```sh
c++ -std=c++17 -I novostone/SequentIR/include -I . \
  novostone/SequentIR/tests/worker7_regression.cpp \
  novostone/SequentIR/src/ir.cpp -o /tmp/worker7-regression
/tmp/worker7-regression
```

## C embedding and native extensions

The C API is an isolated context with ABI version 1. Link the C++ static
library with the C++ driver, libffi and the platform's dynamic loader
library when needed (for example `-lffi -ldl` on Linux). The CMake target
`Novostone::SequentIR` supplies these dependencies. Callbacks return zero for success, and return
nonzero if an error occurred. Input is a NUL-terminated UTF-8 string.
Output arrives through a byte-counted callback; memory is borrowed until the
callback returns. A context is not thread-safe. Use one context per thread or
synchronize access. The caller owns callback state and keeps it alive until
the context is destroyed. Native extensions are trusted.

```c
#include <sequentir/embed.h>
#include <stdio.h>
#include <string.h>

static int output(void *user, const char *s, size_t n) {
    return fwrite(s, 1, n, (FILE *)user) != n;
}
static int echo(seq_context *ctx, const char *input,
                seq_sink sink, void *user) {
    (void)ctx;
    return sink(user, input, strlen(input));
}
int main(void) {
    seq_context *ctx = seq_create();
    if (!ctx) return 1;
    if (seq_register(ctx, "user.echo", echo) ||
        seq_invoke(ctx, "user.echo", "hello", output, stdout)) {
        fprintf(stderr, "%s\n", seq_error(ctx));
        seq_destroy(ctx);
        return 1;
    }
    seq_destroy(ctx);
    return 0;
}
```

All standard libraries are registered with the same API in `stdlib/stdlib.c`.
A C extension can invoke any of the core operations using `seq_core`, call
other registered extensions with `seq_invoke`, or send bytes to the
host-configured sink with `seq_send`. Register the sink using `seq_set_sink`.
The ABI also supports [versioned extension descriptors, shared-library loading
and typed scalar and host aggregate foreign calls](spec/NativeInterop.md). The existing
`seq_bind_foreign` API continues to register interpreter callbacks.

### Standard libraries

The [standard library reference](spec/StandardLibrary.md) documents all 44
exports across 32 namespaces, including each input and output format.
Use `std.library.list` or `seqir libraries` to discover registered exports.

`std.meta.send` canonicalizes and sends an entire parsed module through the
configured sink, while returning the same bytes to the invocation's output.
`std.meta.fragment` parses a function or sequence of declarations by supplying
the version header. `std.meta.function` extracts a selected function's syntax,
which can be processed and reassembled with its dependencies.

## Targets and backends

Implement a target in C++ by deriving `Target` and implementing
`name()`, `latency(Cut)` and `select(Cut)`. The scheduler chooses a
deterministic topological order using the supplied costs. A backend can
override `schedule`, `select`, `allocate`, and `emit`. These callbacks
receive a validated immutable Program and mutable Schedule. The compiler
checks the scheduled order before instruction selection. Custom backend
implementors are responsible for the correctness of their own instruction
selection, register allocations and emission.

```cpp
#include <sequentir/ir.hpp>

struct DemoTarget : sequentir::Target {
    std::string name() const override { return "demo"; }
    unsigned latency(const sequentir::Cut& c) const override {
        return c.op == "mul" ? 5 : 1;
    }
    std::string select(const sequentir::Cut& c) const override { return c.op; }
};
struct DemoBackend : sequentir::Backend {
    std::string emit(const sequentir::Program&, const sequentir::Target&,
                     const sequentir::Schedule& schedule) const override {
        std::string result;
        for (const auto& f : schedule)
            for (const auto& j : f.second)
                for (auto i : j.second.order)
                    result += j.second.selected.at(i) + "\n";
        return result;
    }
};
```

Register custom targets/backends with `Registry::add_target` and
`Registry::add_backend`, then invoke `Registry::compile`. Registry also
supports named analyses and transactional transformations. Invalid rewrites
raise an exception and leave the original program unchanged.

## CCAMR and Xtl

The adapters are external consumers of the respective interpreter APIs.
They do not change either interpreter's global standard library.

- CCAMR: include `sequentir/ccamr.hpp` with the CCAMR include directory and
  compile in C++20 mode. Call `sequentir::ccamr_bridge::install(state)`.
  Each invocation creates a short-lived native context. Execute
  `scripts/sequentir.lua` to obtain the module table. The Lua API exposes
  verify, analyze, fold, format and transform(callback). The callback receives
  IR source and the library table; its output is parsed and verified.
  Configure with `-DSEQUENTIR_BUILD_CCAMR=ON`, build, and run CTest to
  exercise the adapter.

- Xtl: compile `src/xtl.c` against `headstone/Xtl/include`, link the adapter
  and SequentIR with Xtl, and call `seq_xtl_install(interp, ctx)`.
  Source `scripts/sequentir.tcl` to obtain the `seqir` namespace.
  The host must keep the context alive until the interpreter command is
  destroyed. When the enclosing CMake build provides an `xtl` target,
  SequentIR builds the adapter and registers its tests. For a standalone
  build, set `-DSEQUENTIR_BUILD_XTL=ON` and point `CMAKE_PREFIX_PATH` at an
  installed Xtl package if CMake cannot find it.

Both scripting modules operate on canonical source. Analysis returns JSON
facts; rewrite returns a new verified source string. This avoids exposing
borrowed C++ node addresses to scripts.

## Typus in-process verification

The optional `sequentir/typus.hpp` adapter uses the existing Typus C embedding
API, without shelling out. Construct a `TypusOracle` with the Typus SDK
directory and the `spec/SequentIR.typ` book. Pass it to
`verify_with(program, oracle)` to check the native resource invariants and
derive each actual primitive and compatibility judgment with Typus. It also
accepts another `TypeOracle` implementation. The Python-based Typus check
is registered by CMake when Python is available and requires the repository's
Typus SDK.
