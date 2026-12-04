# XBind

XBind is the Tourchstone binding-spec runner and native binding generator. It aims to serve the
same role as SWIG for this tree: read a C API, apply a Lua-written binding spec,
normalize the requested surface, map C types into a target language, then lower
the result through the DomBind runtime libraries.

The implemented slice includes recursive manifest validation, deterministic JSON
IR, compiler-checked C signatures, and native binding emitters for every
registered target (Crystal, D, Free Pascal, Go, Java, Lua, NodeJS, OCaml,
Python, Ruby, Rust, SML/NJ, and Tcl). Use `--capabilities` to inspect each
target's backend. There is no general C header parser. See
[`MANUAL.md`](MANUAL.md) for the spec authoring guide and current binding
coverage.

## Directory map

| Path | Purpose |
| --- | --- |
| `xbind.c`, `xbind.h`, `xbind.hpp` | Small C/C++ API plus a scaffold CLI for discovery and layout checks. |
| `xbind_qamrpp.*` | QaMRpp-backed executor for `.xbind` Lua specs. |
| `xbind_codegen*` | Deterministic IR, exact-signature probes, and target emitters. |
| `MANUAL.md` | Spec authoring guide, target matrix, current repository specs, and limitations. |
| `cmake/XBindQaMRpp.cmake` | CMake locator for the configured `third_party/qamrpp` checkout (`XBIND_QAMRPP_ROOT`). |
| `lxbind/` | Lua helpers used by `.xbind`/`.lua` specs. |
| `typedefs/` | Default per-target C type maps, loaded before user overrides. |
| `stdlib/` | Planned reusable spec/runtime helpers. |
| `compilers/<Target>.c/` | Per-target compiler/lowering stages from XBind IR to DomBind. |
| `dombind/` | Native target runtime/boundary libraries used by generated bindings. |
| `examples/` | Executable examples and spec fixtures. |
| `Dogfooding.xbind` | XBind's self-binding spec for the stable `xbind.h` query surface. |
| `XFeats.schema.json` | Feature-manifest schema for binding transformation features. |

## Target inventory

| Target | DomBind library | Default type map |
| --- | --- | --- |
| D | `dombind/domdbind` | `typedefs/D-Default.sexpr` |
| Go | `dombind/domgobind` | `typedefs/Go-Default.sexpr` |
| Java | `dombind/domjavabind` | `typedefs/Java-Default.sexpr` |
| Lua | `dombind/domluabind` | `typedefs/Lua-Default.sexpr` |
| NodeJS | `dombind/domnodebind` | `typedefs/NodeJs-Default.sexpr` |
| OCaml | `dombind/domocamlbind` | `typedefs/OCaml-Default.sexpr` |
| Python | `dombind/dompybind` | `typedefs/Python-Default.sexpr` |
| Ruby | `dombind/domrubybind` | `typedefs/Ruby-Default.sexpr` |
| Rust | `dombind/domrustbind` | `typedefs/Rust-Default.sexpr` |
| SML/NJ (`SMLNJ`) | `dombind/domsmlnjbind` | `typedefs/SMLNJ-Default.sexpr` |
| Crystal | `dombind/domcrystalbind` | `typedefs/Crystal-Default.sexpr` |
| Free Pascal (`Pascal`) | `dombind/dompascalbind` | `typedefs/Pascal-Default.sexpr` |
| Tcl | `dombind/domtclbind` | `typedefs/Tcl-Default.sexpr` |

## Spec files

Specs are Lua files with either `.xbind` or `.lua` extensions. By convention a
library named `hello` is described by `hello.xbind`, falling back to `hello.lua`.
The spec returns a manifest table built with `lxbind` helpers:

```lua
local xbind = require("lxbind")

return xbind.library {
  name = "hello",
  headers = { "hello.h" },
  targets = {
    xbind.target("D", { module = "hello" }),
    xbind.target("Go", { package = "hello" }),
    xbind.target("Java", { package = "stone.hello", class = "Hello" }),
    xbind.target("Lua", { module = "hello" }),
    xbind.target("NodeJS", { addon = "hello" }),
    xbind.target("OCaml", { library = "hello" }),
    xbind.target("Python", { module = "hello" }),
    xbind.target("Ruby", { extension = "hello" }),
    xbind.target("Rust", { crate = "hello_sys" }),
    xbind.target("SMLNJ", { structure = "Hello" }),
    xbind.target("Crystal", { lib = "LibHello" }),
    xbind.target("Pascal", { unit = "hello" }),
    xbind.target("Tcl", { package = "hello" }),
  },
  functions = {
    xbind.func("hello_add", {
      returns = "int",
      params = { xbind.param("left", "int"), xbind.param("right", "int") },
    }),
  },
}
```

Each emitter parses its target's default type map, then applies library overrides
and target-local overrides, in that order. Requested `stdlib` entries are retained
as metadata; their placeholder implementations are not executed.

Each spec selects its targets explicitly. See the [manual](MANUAL.md#type-maps)
for each emitter's supported types and ownership conventions.
See `MANUAL.md` for the per-spec coverage table.

## Build and smoke checks

Standalone build:

```sh
cmake -S tourchstone/xbind -B /tmp/opencode/xbind-build -DXBIND_BUILD_TESTS=ON
cmake --build /tmp/opencode/xbind-build
ctest --test-dir /tmp/opencode/xbind-build --output-on-failure
```

Useful CLI probes:

```sh
/tmp/opencode/xbind-build/xbind --list-targets
/tmp/opencode/xbind-build/xbind --check-layout tourchstone/xbind
/tmp/opencode/xbind-build/xbind --find-spec hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --dump-spec hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --dump-ir hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-check hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-crystal hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-d hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-go hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-java hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-java-class hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-lua hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-nodejs hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-ocaml hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-ocaml-ml hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-pascal hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-python hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-ruby hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-rust hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-smlnj hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-smlnj-c hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --emit-tcl hello tourchstone/xbind/examples/hello
```

The `--check-spec` and `--dump-spec` commands execute the spec with the
configured QaMRpp Lua-compatible interpreter (`XBIND_QAMRPP_ROOT`, normally
`third_party/qamrpp` or `${LIBSTONE_THIRD_PARTY_DIR}/qamrpp`). The build also
emits `libqamrpp_xbind.so`, a QaMRpp native module that exposes the same
XBind/LxBind constructor surface to QaMRpp hosts.

DomBind remains opt-in because each runtime may require a different SDK:

```sh
cmake -S tourchstone/xbind -B /tmp/opencode/xbind-build \
  -DXBIND_BUILD_DOMBIND=ON -DDOMBIND_LUA=ON
```

## Implementation pipeline

1. Resolve the spec (`<library>.xbind`, then `<library>.lua`) and execute it with
   `lxbind` on the Lua path through QaMRpp.
2. Validate dense arrays, constructor kinds, names, duplicates, annotations and types.
3. Preserve typedefs, target options, function/parameter annotations in JSON IR.
4. Emit exact C++ function-pointer assertions; the compiler verifies the headers.
5. Resolve target defaults, library overrides and target-local overrides.
6. Emit glue for the target's native C boundary.
7. Compile and execute hello and self-binding modules in the test suite.

Header AST ingestion, source spans, automatic ownership, records, callbacks,
out-buffer marshalling and the other language emitters remain future work.

See [`REGIMEN.md`](REGIMEN.md) for the staged validation plan.

## Binary interoperability

See [Libstone native interoperability](INTEROPERABILITY.md) for offline
discovery, manifest-to-export mapping, compiler checks and backend capabilities.
