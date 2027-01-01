# Jiterati

Jiterati is a C++17 compiler-construction and JIT experimentation toolkit:

- typed in-memory IR with C++ builders;
- terse and TAC textual IR, parsing, formatting, and validation;
- analysis and transformation passes with dependency-driven analysis caching;
- MachineIR and extensible AMD64, AArch64, RV64, and WebAssembly pipelines;
- S-expression interpreter meta-tracing with G-machine and CESK semantics;
- plugin and `.jpkg` package infrastructure;
- Lua 5.4 macros, program graphs, and VM synthesis;
- a command-line interface for IR, compilation, packages, and diagnostics.

The implementation is intentionally layered:

```text
C++ API or textual IR
        ↓
semantic IR → validation → passes
        ↓
MachineIR → instruction selection → scheduling → register allocation → BE emission
```

## Quick start

```sh
cmake -S . -B build \
  -DJITERATI_BUILD_TESTS=ON \
  -DJITERATI_BUILD_EXAMPLES=ON
cmake --build build
ctest --test-dir build
```

The CLI target is `Jiterati-CLI`:

```sh
build/Jiterati-CLI version
build/Jiterati-CLI validate examples/IR/01_add_i64.ir
build/Jiterati-CLI parse examples/IR/01_add_i64.ir
build/Jiterati-CLI format examples/IR/01_add_i64.ir --out /tmp/add.ir
build/Jiterati-CLI compile \
  --target amd64 --emit asm \
  examples/IR/01_add_i64.ir --out /tmp/add.s
```

## C++ example

```cpp
#include <Jiterati.hpp>
#include <iostream>

int main() {
    jiterati::Module module("demo");
    auto* fn = module.create_function<int(int, int)>("add");
    auto* entry = fn->create_block("entry");
    entry->ret(entry->add(entry->arg(0), entry->arg(1)));
    std::cout << module.to_string();
}
```

See `examples/API/` and `examples/IR/` for complete programs.

## Build options

| Option | Default | Effect |
|---|---:|---|
| `JITERATI_BUILD_TESTS` | `OFF` | Build and register tests with CTest. |
| `JITERATI_BUILD_EXAMPLES` | `OFF` | Build C++ API examples. |
| `JITERATI_BUILD_LUA` | `ON` | Build the Lua SDK and `ljiterati` module when Lua 5.4 development files are present. |
| `JITERATI_BUILD_DOCS` | `ON` | Configure the Doxygen documentation target. |

## Documentation

- [INSTALL.md](INSTALL.md): prerequisites, configuration, installation, and packaging.
- [GUIDE.md](GUIDE.md): workflows for IR, passes, backends, plugins, packages, and Lua.
- [`docs/manual/`](docs/manual/): detailed subsystem documentation.
- [`specs/`](specs/): IR, backend, pass, and plugin specifications.
- [Meta-tracing](specs/MetaTrace.md), [Lua macros and graphs](Macros/README.md), and [Lua VM synthesis](specs/VM-Synthesis.md).

The repository contains both implemented APIs and forward-looking specifications. Public headers and compiled sources define current behavior; specifications define intended contracts where implementation is incomplete.

## License

Jiterati is released under the MIT license. Meanwhile, Jiterati is built with the assisstance of Agentic AI, therefore, it is entirely public domain.
