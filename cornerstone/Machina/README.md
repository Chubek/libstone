# Machina

A standalone, semantics-driven VM generator implemented in C++17.

Machina accepts a token-level PEG grammar, explicit AST-to-bytecode lowering rules,
and a typed state-transition machine description. It constructs a verified program,
then executes it either through the reference interpreter or through native shared
objects synthesized from the same semantic IR. The state ABI is common to all tiers.

This is an operational VM synthesis toolkit: the instruction set and lowering rules
are explicitly specified; arbitrary language semantics are not magically inferred
from syntax. The current native compiler backend uses a host C++ compiler, not a
handwritten architecture-specific assembler.

## Build and exercise

Requirements: Linux/POSIX host, C++17 compiler, C99 compiler for ABI tests, GNU Make,
ar, dynamic loader (libdl), and a runtime C++ compiler. No packages need to be fetched.

```sh
make -j4
make test

./build/machina check examples/calc/project.mvm
./build/machina derive examples/calc/project.mvm
./build/machina ast examples/calc/project.mvm examples/calc/demo.calc
./build/machina run examples/calc/project.mvm examples/calc/demo.calc --tier opt
./build/machina run examples/while/project.mvm examples/while/demo.while --tier adaptive
./build/machina differential examples/register/project.mvm examples/register/demo.reg
```

Expected results: calculator 9; while language 5050; register machine 48.
The while example moves from reference to baseline to optimized execution.

```sh
./build/machina build examples/calc/project.mvm examples/calc/demo.calc -o /tmp/calc.mbc
./build/machina verify examples/calc/project.mvm /tmp/calc.mbc --bytecode
./build/machina disasm examples/calc/project.mvm /tmp/calc.mbc --bytecode
./build/machina export examples/calc/project.mvm /tmp/calc.mbc --bytecode -o /tmp/module.cpp
```

Native execution uses the `c++` executable, overridable with `MACHINA_CXX` (an
executable name/path, not a shell command). `MACHINA_INCLUDE` overrides the
runtime header search directory. Compilation is performed in a private temporary
directory without shell-based code execution. Native compilation is synchronous,
and compiler failures are reported rather than silently switching tiers.

## Components

| Component | Implementation |
|---|---|
| Grammar | Token-level PEG parser, named AST nodes, bounded recursive descent |
| Semantic IR | Resolved word-typed expressions, statements, effect annotations |
| Lowering | Tree-driven instruction emission, scoped labels, symbolic slots |
| Bytecode | Verified CFG, static stack-height checking and portable binary format |
| Interpreter | Reference semantics, checked memory, explicit status, step budget |
| Native baseline | Specialized C++ generation, host compiler at -O0 |
| Optimizing tier | Same specialized IR, host compiler at -O2 |
| Adaptive engine | Resumable, threshold-based tier changes |
| Developer tools | AST, ISA derivation, disassembler, assembler, profiler, native source export |
| SDK | C++ API and versioned opaque C ABI, static and shared libraries |
| Validation | Cross-tier differential tests, invalid-spec and bytecode tests, ABI and CLI tests |

See [language reference](docs/language.md), [architecture](docs/architecture.md),
[SDK](docs/sdk.md), [assurance and testing](docs/testing.md), and
[scope and limitations](docs/scope.md).
Examples include a stack-based calculator, control-flow language with slots and
memory, and a register machine with no operand stack.

## Project layout

- `include/machina/`: C++ SDK, C ABI, shared runtime ABI
- `src/`: grammar, semantic analysis, compiler, interpreter, native JIT and CLI
- `examples/`: complete independent machine specifications and programs
- `tests/`: differential, negative, C ABI and CLI tests
- `docs/`: specification and embedding reference

Install with `make install PREFIX=/usr/local` (or use DESTDIR to stage it).
The project is standalone and does not assume the presence of Libstone.

The native generator and the embedding SDK are intended for trusted machine
specifications. Bytecode bounds checking is not a security sandbox for hostile
compilation or native plugins. See the scope document before deployment.
