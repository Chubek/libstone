# ArchBFO: Arch Binary File Object

ArchBFO is a C++20 descriptor-driven binary object toolkit with a C11 ABI,
portable BFOIR, an ahead-of-time C++ descriptor emitter, and a public SDK.
No format-specific C++ parser is needed for the shipped profiles: record
layout, recognition, table traversal, mappings and output layout recipes are
data in `formats/*.abfo`. File bytes are retained independently of the
canonical entities, so exact emission does not throw away format-specific
information.

## Build and run

From the repository root:

```sh
make -C archstone/ArchBFO
make -C archstone/ArchBFO check
make -C archstone/ArchBFO install PREFIX=/desired/prefix
```

The default build uses the repository's actual Simdette implementation to
search for string terminators. Use `SIMDETTE=0` for the scalar implementation
or set `SIMDETTE_INCLUDE` to an installed Simdette headers directory. The
selected CPU architecture is Simdette's compile-time default; use suitable
compiler flags for your deployment. No unsupported instruction set is
selected at runtime by ArchBFO.

```sh
cd archstone/ArchBFO
export ARCHBFO_FORMAT_PATH="$PWD/formats"
build/archbfo formats
build/archbfo inspect /bin/ls
build/archbfo sections example.o
build/archbfo symbols example.o
build/archbfo relocations example.o
build/archbfo verify example.o
build/archbfo compile formats/elf64le.abfo -o elf64le.bfoir
build/archbfo compile elf64le.bfoir --native -o elf64le.hpp
build/archbfo convert example.o --format elf64le -o copy.o
```

The Make build is tested on Linux with GCC. The optional CMake entry point
is `-DLIBSTONE_BUILD_ARCHBFO=ON` at Archstone level; standalone CMake also
exists. The core requires a compiler that supports 128-bit integer arithmetic
for relocation evaluation. Atomic CLI publication is POSIX-specific.

See **[DSL and SDK](docs/DSL.md)** and **[coverage](docs/COVERAGE.md)**.

## Three forms of the same descriptor

1. Source: parse source at runtime into a typed immutable program.
2. BFOIR: compile once into binary version 1 (scalar-only descriptors) or 2 (extended relocation fields/bias; little-endian framing);
   deserialize and structurally validate, without reparsing text.
3. Native: generate C++ initialization code for the typed program and compile
   with the application's C++ compiler. No source parsing or BFOIR reader is
   needed by the generated function. This uses the shared evaluator, not
   a separate fully-specialized/JIT machine-code decoder.

The core reader never executes or maps object code as executable. Native
providers are trusted host code, not sandboxed. Structural verification is
not proof that an object is safe to load or link.
