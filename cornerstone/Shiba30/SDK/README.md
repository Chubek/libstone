# Shiba30 C++20 SDK

The header <shiba30/sdk.hpp> wraps the existing Shiba30 C ABI. Link the
Shiba30 library once. The wrapper has no separate binary or runtime.

## Build

From the libstone root, with the dependencies in the parent README installed:

    cmake -S cornerstone/Shiba30 -B build/shiba -DSHIBA30_BUILD_TESTS=ON
    cmake --build build/shiba -j2
    ctest --test-dir build/shiba -R '^shiba\.sdk\.' --output-on-failure
    cmake --install build/shiba --prefix "$PWD/prefix"

In a consuming CMake project, use the installed Shiba30 package or the
Shiba30 source subdirectory. The target supplies include paths, C++20 and
the link dependency.

~~~cmake
find_package(Shiba30 CONFIG REQUIRED)
add_executable(inspect inspect.cpp)
target_link_libraries(inspect PRIVATE Shiba30::sdk)
~~~

For an existing build, compile the example from cornerstone/Shiba30:

    c++ -std=c++20 -Iinclude -ISDK/include SDK/examples/send.cpp \
        -L../../build/shiba -Wl,-rpath,"$PWD/../../build/shiba" -lshiba30 -o send
    ./send

## Embed the compiler

~~~cpp
#include <shiba30/sdk.hpp>
#include <iostream>

int main() try {
    shiba30::session s;
    s.define("ANSWER=42").capture();
    s.on(SH_ANALYZE, [](shiba30::translation t) {
        std::cerr << t.count() << " AST nodes\n";
    });
    auto json = s.compile("int answer = ANSWER;", "answer.c", {.target = "graph"});
    std::cout << json;
    std::cerr << s.take_stderr();
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
~~~

- compile and compile_file run the MuLL pipeline. options defaults to AST,
  JSON and memory. The returned string preserves binary data including NUL.
  For file or mmap delivery set sink and path and read the destination.
  The source target skips parsing. The graph and linear targets run adaptation.
- parse consumes prepared C without preprocessing, ordinary passes or rendering.
  semantics() enables built-in C23 checks and runs native SH_DESUGAR passes
  beforehand. Register one with session.desugar(callback) or
  session.on(SH_DESUGAR, callback). Unused ATX registrations are allowed.
  Each reachable extension must be lowered to ordinary C before checking;
  syntax-only parses retain extension nodes. Prepared parsing disables Lua stages.
  See SDK/tests/core.cpp for an end-to-end example.
- preprocess returns prepared text. preprocess_virtual resolves include and
  embed names by exact map key, disables filesystem fallback and disables
  scripts. It does not sandbox callbacks. To parse that text, call parse on
  the returned string. That starts a new translation and resets the location
  map, so query original locations before parsing.
- capture redirects the native stdout and stderr writers. take_stdout and
  take_stderr return accumulated bytes and clear the corresponding buffer.
- native() borrows the underlying context for other C API operations.
  Never free it. Use one session per concurrent compilation.

## Extensions and transformations

[The send example](examples/send.cpp) adds a statement grammar, checks
arity and child contracts, and finds matching nodes. rules returns owned
copies. remove_rule removes one grammar by index. The engine stores contracts
separately. Pass two null pointers to child to clear a child constraint.

~~~cpp
shiba30::session s;
s.hook(SH_DIRECTIVE, "answer", [](shiba30::translation, shiba30::request r) {
    return "int " + std::string(r.argument) + " = VALUE;";
});
auto code = s.preprocess_virtual("#include \"defs.h\"\n#answer result\n",
                                 {{"defs.h", "#define VALUE 42\n"}});
auto t = s.parse(code);
~~~

Hook results go to the ABI writer. For a sink or a language parser that
produces no bytes, return an empty string. A language parser builds children
before parents with add and set_root. Pass callbacks receive a translation.
Use find or walk to collect IDs, then rewrite or replace after traversal.
Call validate after manual edits. The pipeline checks contracts after each
pass. IR adapters can clear_ir, emit instructions and connect them with
named relations. See [core tests](tests/core.cpp) and [pipeline tests](tests/pipeline.cpp).

## Native shards

Call `session.load_shard("/path/to/shard.so")` before compiling. Tourchstone
Dynload opens the library, and Shiba30 resolves its `shiba30_shard_v1` entry
point. Export that function using the C ABI in
[`shiba30_shard.h`](../include/shiba30_shard.h). Its dispatch table names the
shard and lists its passes with their phases. A pass receives a borrowed
context and a host function table for AST, IR, source, and diagnostic
operations; the shard can use that table without linking against `libshiba30`.

Passes run in registration order within each phase, alongside `session.on`
passes. They follow the same pipeline rules, including when desugaring runs.
Names must be unique within the session. A rejected load registers no passes;
a successful load stays active across translations until the session is
destroyed. Shards are trusted native code, independent of Lua plugins and the
script enable/disable setting. See [the test shard](tests/shard_fixture.c) for
a minimal implementation.

## Ownership and failures

A noncopyable, nonmovable session owns its context and registered callables.
Captured references must outlive callback use. Replacing a hook retains the
old callable until session destruction. Avoid recursive compilation,
configuration during callbacks and destruction of an active session.
A translation borrows the session and always refers to its current results.
IDs and source offsets belong to one translation. A new compilation, parse
or preprocessing run can invalidate them even on failure. Strings, nodes,
instructions and edges returned by value own their data. Request views and
walk callback references expire on return.

Failed native operations throw shiba30::error. Hook and pass exceptions
become Shiba30 diagnostics at the ABI boundary. Walk rethrows the original
exception after returning from the C visitor. Registration calls apply
individually. A failed chain does not roll back earlier configuration.
