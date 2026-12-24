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
and typed scalar foreign calls](spec/NativeInterop.md). The existing
`seq_bind_foreign` API continues to register interpreter callbacks.

### Standard libraries

The standard libraries provide the following native entry points. All input is textual.
For requests with a selector, a newline separates it from the IR or payload.

| Library | Exports | Input |
| --- | --- | --- |
| std.meta | parse, fragment, function, send | whole IR; function fragment; function name + IR; IR |
| std.sink | write | payload |
| std.verify | check | IR |
| std.serialize | encode | IR |
| std.deserialize | decode | serialized IR |
| std.analysis | facts | IR |
| std.rewrite | fold | IR |
| std.target | compile | target + IR |
| std.schedule | list | target + IR |
| std.eval | run | function and arguments + IR |
| std.symbols | list | IR |
| std.interop | list | IR |
| std.cfg | edges | IR |
| std.linear | resources | IR |
| std.type | layout | type |
| std.memory | allocate, release, used, read, write | byte size, region, empty, region offset + length/data |
| std.memory | copy, align_up | destination region and offset, source region and offset, length; offset and alignment |
| std.version | get | empty |
| std.library | list | empty |
| std.text | length, utf8_length, trim | text |
| std.math | sum | whitespace-separated u32s |
| std.bits | popcount | u32 |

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
