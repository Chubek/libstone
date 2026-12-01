# CCAMR by example

Run these commands from `headstone/CCAMR`. Lua examples use assertions to
show the expected behavior and return a result. In file mode the development
CLI does not print that result; a successful run exits with status 0.

## Lua

```sh
cmake -S . -B build-examples -DCCAMR_BUILD_CLI=ON -DBUILD_TESTING=OFF
cmake --build build-examples --target ccamr_cli
cli=./build-examples/ccamr_cli

for example in examples/lua/[0-9][0-9]_*.lua; do
    "$cli" --check-type --lib-path examples/lua/libs "$example" || exit 1
done
```

| Example | What it shows |
| --- | --- |
| [`01_closures.lua`](lua/01_closures.lua) | Independent upvalues, varargs, multiple results, and nil slots |
| [`02_metatables.lua`](lua/02_metatables.lua) | Method lookup, overloaded arithmetic, and `__tostring` |
| [`03_scope_and_errors.lua`](lua/03_scope_and_errors.lua) | `<close>`, error-object identity, `pcall`, and `xpcall` |
| [`04_coroutines.lua`](lua/04_coroutines.lua) | Yielding and sending values back into a suspended coroutine |
| [`05_strings_and_bytes.lua`](lua/05_strings_and_bytes.lua) | Lua patterns, binary data, and UTF-8 code points |
| [`06_load_and_dump.lua`](lua/06_load_and_dump.lua) | Text compilation with a custom environment and bytecode round trips |
| [`07_functools.lua`](lua/07_functools.lua) | Packed lists, mapping, folding, partial application, currying, and cooperative `pmap` |
| [`08_csp.lua`](lua/08_csp.lua) | Unbuffered channels, `poll`, fiber joins, and channel closure |
| [`09_annotations.lua`](lua/09_annotations.lua) | Function, local, and loop annotations with `--check-type` |
| [`10_typing_terms.lua`](lua/10_typing_terms.lua) | Runtime terms, joins, meets, arrows, and an explicitly invoked `NewTerm` callback |
| [`11_meta_inspection.lua`](lua/11_meta_inspection.lua) | Tokens, symbols, directives, and annotated AST serialization |
| [`12_directive_macro.lua`](lua/12_directive_macro.lua) | A directive-triggered macro that inserts a typed declaration |
| [`13_ppx_nodes.lua`](lua/13_ppx_nodes.lua) | Building, traversing, rewriting, and validating PPX nodes in Lua |
| [`14_library_path.lua`](lua/14_library_path.lua) | Loading a namespaced Lua library with `meta.load_library` |
| [`15_file_read.lua`](lua/15_file_read.lua) | Reading a file under the CLI's read policy and closing it with `<close>` |

Try opt-in checking and inspect the same annotated AST in several formats:

```sh
"$cli" examples/lua/fixtures/typing_mismatch.lua               # succeeds
"$cli" --check-type examples/lua/fixtures/typing_mismatch.lua  # expected type error
"$cli" --emit sexpr --semantic examples/lua/09_annotations.lua
"$cli" --emit json --spans examples/lua/09_annotations.lua
"$cli" --emit yaml examples/lua/09_annotations.lua
"$cli" --emit bson --output build-examples/annotations.bson examples/lua/09_annotations.lua
"$cli" --emit sexpr --output-mmap build-examples/annotations.sexpr examples/lua/09_annotations.lua
"$cli" --directives examples/lua/fixtures/ppx_input.lua
```

## C++17 API

The examples use the public headers directly. The same sources can also build
against the installed `Headstone::CCAMR` CMake target.

| Example | What it shows |
| --- | --- |
| [`basic.cpp`](basic.cpp) | `run`, diagnostics, limits, and backend discovery |
| [`engine.cpp`](cpp/engine.cpp) | Registering a C++ callback and host global, compiling with type checks, and executing a program |
| [`retained.cpp`](cpp/retained.cpp) | Keeping a returned table or closure alive after the chunk finishes |
| [`frontend.cpp`](cpp/frontend.cpp) | Inspecting parsed hints and directives, then serializing, emitting, and recompiling the AST |
| [`ir_pipeline.cpp`](cpp/ir_pipeline.cpp) | Lowering source to IR, round-tripping binary IR, and running both VM dispatch paths |
| [`ppx_filter.cpp`](cpp/ppx_filter.cpp) | A C++ PPX executable that uses Lua to rewrite the AST it receives over stdin |

```sh
mkdir -p build-examples
for source in examples/basic.cpp examples/cpp/*.cpp; do
    name=${source##*/}
    c++ -std=c++17 -Iinclude "$source" -o "build-examples/${name%.cpp}" || exit 1
done
for name in basic engine retained frontend ir_pipeline; do
    "./build-examples/$name" || exit 1
done
```

On a platform with the CLI's process adapter, run the external PPX example.
The fixture asserts that the filter changed `41` to `42`; type checking runs
on the rewritten source.

```sh
"$cli" --check-type --ppx ./build-examples/ppx_filter examples/lua/fixtures/ppx_input.lua
```

## C11 ABI

[`evaluate.c`](c/evaluate.c) sets a host global, runs Lua, and reads a typed
result. [`callbacks.c`](c/callbacks.c) registers a C callback with user data,
reads a borrowed Lua table inside the callback, then calls the same function
from C and releases its owned result list.

Compile the C examples as C11. Each executable links exactly one C++17
translation unit, [`ccamr_shim.cpp`](c/ccamr_shim.cpp), that defines
`CCAMR_C_IMPLEMENTATION`. Use the C++ driver for the link step.

```sh
mkdir -p build-examples
c++ -std=c++17 -Iinclude -c examples/c/ccamr_shim.cpp -o build-examples/ccamr_shim.o
for name in evaluate callbacks; do
    cc -std=c11 -Iinclude -c "examples/c/$name.c" -o "build-examples/$name.o" || exit 1
    c++ "build-examples/$name.o" build-examples/ccamr_shim.o -o "build-examples/$name" || exit 1
    "./build-examples/$name" || exit 1
done
```

See the [embedding](../docs/embedding.md), [typing](../docs/typing.md), and
[`meta` and PPX](../docs/meta.md) guides for API details.
