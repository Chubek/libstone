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

## Rust memory semantics

Include `<shiba30/rust_memory.hpp>` to analyze a lowered Rust function with
`shiba30::rust_memory::analyze`. This opt-in, header-only extension takes its
own control-flow graph and never runs the C semantic analyzer or changes a
Shiba30 session. For example, the write below is accepted because it follows
the last use of the shared loan:

~~~cpp
#include <shiba30/rust_memory.hpp>

namespace memory = shiba30::rust_memory;
using memory::operation;

memory::body function{
    .places = {{.writable = true}},
    .loans = {{.target = 0}},
    .blocks = {{.events = {{operation::borrow_shared, 0, 0},
                           {operation::use_shared, memory::none, 0},
                           {operation::write, 0}},
                .successors = {}}},
    .initially_initialized = {0},
};
auto issues = memory::analyze(function); // Empty
~~~

- Supply stable place, loan and block IDs (indices into the corresponding
  tables). Represent each aggregate with its complete tree of disjoint
  fields. Set `copyable` per place and `has_drop` if the type itself implements
  `Drop`. A direct write or mutable borrow requires a writable place and
  writable ancestors; a live, unassigned immutable root can be initialized
  as a whole once.
- Roots have live storage at entry, and `initially_initialized` lists the
  roots whose values are present. `storage_dead` ends a root’s storage and
  invalidates its loans; `storage_live` starts fresh, uninitialized storage.
  `drop` is an explicit consuming operation (a read for `Copy` values).
  Full and partial moves, reinitialization, and reads are checked across
  branches and loops.
- Each loan has one static borrow event. For a reborrow, name the authorizing
  loan as its parent. `use_shared` and `use_mut` keep that loan live through
  the access; omit the target to access its entire referent. `use_mut` mutates
  an initialized referent in place. Last-use liveness, loan availability at
  joins, and overlapping shared and mutable accesses are checked separately.
- A terminal block can end in one or more `escape` events to return
  references. Mark a root `can_escape` only when the lowering has established
  that its caller-owned or static storage outlives the required return
  lifetime. Simultaneously returned references retain their aliasing checks.
- Results identify the block and event, with a place or loan when relevant.
  Use `<shiba30/rust_memory_diagnostics.hpp>` and `to_diagnostic` to apply
  SDK formatting with a source range supplied by the lowering.

The checker uses conservative control-flow joins. It is not a Rust parser or
a replacement for `rustc`: the caller supplies type, place, and lifetime
facts. The input model does not express dynamic indexing, arbitrary pointer
dereferences, two-phase borrows, `UnsafeCell`, implicit destructor execution,
or generic lifetime inference. Lower unsupported operations into equivalent
supported events when possible; an access can only be widened to a whole
place when that preserves its ownership effect.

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

## Analysis modules

The following C++20 headers work with the SDK. Include the modules you use.
For example, to inspect a branch merge,
link against Shiba30::sdk and run this program.

```cpp
#include <shiba30/lowering.hpp>
#include <iostream>

int main() {
    shiba30::session s;
    auto unit = s.parse("int f(int x){int y=0;if(x)y=1;return y;}", "demo.c");
    shiba30::semantic_model model(unit, "demo.c");
    for (auto fn : model.functions()) {
        auto ir = shiba30::lower(model, fn);
        for (const auto& v : ir.values)
            if (v.op == "phi" && v.incoming.size() > 1)
                std::cout << model.syntax().get(v.origin).text << " merges "
                          << v.incoming.size() << " paths\n";
    }
}
```

### Source and semantic queries

- `declarations.hpp` copies an AST into a `syntax_snapshot`. IDs belong to that
  snapshot. A subsequent parse on the same session leaves the copy intact.
- `semantic.hpp` copies the native selected provider's semantic facts; it
  no longer performs a second independent name/type analysis. Use
  `model.symbols().declaration_of(use)`, `model.references_to(decl)`,
  `model.type_fact(id)`, `model.type_of(id)` and `model.status()`. A function
  definition's scalar projection represents its result type. Unsupported
  projections remain unknown; check `known()`. Register replacement models
  or additive rules with `session::register_semantic_model` and
  `session::register_semantic_rule`, select with `set_semantic_model`.
  Construction requests analysis when the native facts are not run or stale;
  it may therefore run provider callbacks and change native diagnostics. It
  retains invalid or incomplete results rather than throwing on analysis
  failure, so check `status()` and inspect `diagnostics()` before relying on
  facts. The snapshot owns its syntax, facts and diagnostics and does not
  update after edits or a new translation. `symbols().lookup()` only covers
  file-scope ordinary names; use declaration IDs for resolved local references.
  See [Frontend services](../FRONTEND-SERVICES.md).
- `target.hpp`, `types.hpp` and `datalayout.hpp` model 8-bit bytes, conventional
  integer widths, pointers, float/double, and simple fixed arrays. Choose
  ILP32, LP64 (default), or LLP64 and a 4- or 8-byte wide scalar alignment.
  `data_layout::record` returns byte offsets, size including tail padding and
  alignment for ordinary structs and unions. Packed records, bit-fields,
  long double and ABI-specific calling conventions require separate handling.
- `source_manager.hpp` stores named byte buffers with one-based lines and byte
  columns. `diagnostics.hpp` formats diagnostics and applies non-overlapping
  edits to half-open byte ranges in the original buffer. Use prepared source
  for AST offsets. The legacy `diagnostics.hpp` convenience structures are
  retained for compatibility. `diagnostic_engine.hpp` is the authoritative
  LibDiag-backed record, policy, catalog and rendering API;
  `repair_engine.hpp` registers providers and validators and previews ranked
  candidate edits. The AST snapshot itself does not retain all expansion
  provenance.

### Control flow and dataflow

- `cfg.hpp` builds statement-level blocks for compounds, declarations,
  expression statements, if/else, while, do/while, for, break, continue and
  return. Branch successors are ordered true then false. Switch, labels,
  goto and custom statements throw. The synthetic exit may be unreachable.
- `ssa.hpp` supplies value IDs, ordered instructions and predecessor-indexed
  phi inputs. Record local definitions and reads, then call `finish()` to
  resolve deferred predecessors including backedges. Single-input phis are
  retained. `verifier.hpp` checks block targets, reachability, definition
  ownership, dominance, phi coverage and phi type consistency. Its checks are
  structural and do not establish C expression legality.
- `lowering.hpp` lowers plain signed int functions with automatic int locals,
  decimal integer literals, simple assignments, arithmetic and comparisons,
  increment/decrement and the structured statements above. Literal spelling
  is available through the origin node. Use semantically checked input.
  Unsupported expressions such as calls, short-circuit logic and memory
  accesses throw. This is an opt-in SDK representation separate from the
  default MuLL structural IR.
- `points_to.hpp` solves flow-insensitive address and copy constraints supplied
  by the caller. Use `escape` for unknown targets and call `solve()` after
  changes. `alias.hpp` compares target sets assuming distinct concrete object
  IDs for disjoint objects. Missing or incomplete facts produce may-alias.

### Tooling

- `analysis_manager.hpp` caches copyable analysis results by name and type for
  one unit. Cached references expire on invalidation. In `pass_manager.hpp`
  a pass returns true on mutation. The manager clears the cache after a
  change or an exception. Callers must invalidate after external mutation.
- `compilation_database.hpp` accepts a parsed JSON array via
  `compilation_database::from_json(nlohmann::json::parse(input))`. The caller
  supplies the JSON header. Lookup uses lexically normalized paths and
  preserves multiple commands per file. Command strings remain opaque.
- `incremental.hpp` tracks changed files and transitive dependents using
  caller-supplied include edges. Rebuild callbacks receive the filename and
  bytes and should throw on failure. Failed files remain pending. Rebuilds
  operate on whole files, without subtree reuse.

Run the integrated tests with `ctest -R shiba.sdk.analysis_modules` from the
Shiba30 build directory.


## Language-neutral frontend profiles

Include `<shiba30/frontend.hpp>` for the extensible profile registry
and C23 reference profile. Link `Shiba30::frontend` and include
`<shiba30/frontend_manifest.hpp>` to obtain the standard C23/Pascal/Scheme
registry or load YAML language manifests. The [core manual](../Core/README.md)
describes explicit service roles, inheritance, scoped ownership, diagnostics
and script-defined semantic models.

Separate build targets expose reusable providers and extensions:

- `Shiba30::providers`: Tria, Aurocks, NeoTMG, ASDL contracts.
- `Shiba30::extensions`: Firestone LibMeta/LibRewrite PPX, LibLR DFA lexer,
  typed AST builders and compositional C23 ATX.
- `Shiba30::frontend_ir`: real Firestone LibFront/LibIR and verified MLVM
  dialect exports (no code generation).

Each independent language owns its actual grammar, semantic model and
language-specific IR. These services are composable; they do not impose
C23 scoping, type, or AST conventions on other languages.
