# XBind target compilers

Each subdirectory is the planned lowering stage for one target language. A target
compiler consumes normalized XBind IR and emits target glue that uses the matching
DomBind runtime library.

Current target directories:

- `D.c` -> `dombind/domdbind`
- `Go.c` -> `dombind/domgobind`
- `Java.c` -> `dombind/domjavabind`
- `Lua.c` -> `dombind/domluabind`
- `NodeJS.c` -> `dombind/domnodebind`
- `OCaml.c` -> `dombind/domocamlbind`
- `Python.c` -> `dombind/dompybind`
- `Ruby.c` -> `dombind/domrubybind`
- `Rust.c` -> `dombind/domrustbind`
- `SMLNJ.c` -> `dombind/domsmlnjbind`
- `Crystal.c` -> `dombind/domcrystalbind`
- `Pascal.c` -> `dombind/dompascalbind`
- `Tcl.c` -> `dombind/domtclbind`

The first backend should implement a small traceable pipeline:

1. accept an XBind IR dump,
2. resolve target type mappings,
3. request DomBind primitives,
4. emit source files plus a target-native smoke test.

Current status: `../xbind_codegen.cpp` implements the JSON spec IR, compiler
signature checks, and the Lua, Python and Ruby emitters through DomBind. The
remaining targets (Crystal, D, Free Pascal, Go, Java, NodeJS, OCaml, Rust,
SML/NJ, and Tcl) have dedicated files under `../xbind_codegen_*.cpp`. Every
registered target has a working emitter; the code generation tests compile and
run real native bindings (with SDK-dependent tests skipping when a toolchain is
unavailable). Next steps:

1. add header AST/source-span ingestion alongside the exact compiler checks;
2. extend the same IR to additional target emitters;
3. add records, callbacks, buffers and automatic ownership with runtime tests.
