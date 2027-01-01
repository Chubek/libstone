# P8CC

P8CC is the Mortarstone Pascal-P8 compiler, interpreter, and linter.

1. [Pascal-P8](PascalP8/README.md) parses source and can rewrite closed
   Boolean expressions with ASDL before semantic lowering.
2. [P8IR](P8IR/README.md) bridges semantic lowering and instruction selection.
   Wetstone analyzes typed expressions, and a QSynth-generated kernel
   cross-checks eligible 16-bit folds.
3. [P8Code](P8Code/README.md) verifies the selected instructions. MLVM emits
   canonical P8BC objects, and Machina interprets supported scalar frames.
   The P8 interpreter handles the rest of the instruction set.

The [standard library](stdlib/README.md) provides portable integer and ASCII
routines, plus optional clock and byte-stream operations backed by the host.

## Unified driver

Build and test with `make check`, or configure P8CC with CMake:

```sh
cmake -S mortarstone/P8CC -B mortarstone/P8CC/build
cmake --build mortarstone/P8CC/build
```

Use [bin/p8cc](bin/p8cc) from the source tree, or `p8cc` after installation.
The driver uses Python 3 and finds the existing tools in the P8CC build
tree, alongside an installed driver, or on `PATH`. Use `--build-dir DIR`
or `P8CC_BUILD_DIR` for a custom CMake build directory.

```sh
cd mortarstone/P8CC
bin/p8cc check PascalP8/examples/arithmetic.p8pas
bin/p8lint --diagnostics=json PascalP8/examples/arithmetic.p8pas
bin/p8cc compile -O PascalP8/examples/arithmetic.p8pas -o arithmetic.p8
bin/p8cc interpret arithmetic.p8
bin/p8cc disassemble arithmetic.p8
bin/p8cc optimize arithmetic.p8 -o smaller.p8
bin/p8cc native -O PascalP8/examples/arithmetic.p8pas -o arithmetic.s
```

`check`, `run`, `disassemble`, `optimize`, `normalize` and `native` recognize
`.p8pas` and `.pas` as Pascal source. For Pascal source, the driver accepts
`--repair`, `--diagnostics=json`, `--trace-pipeline` and `--rewrite`. `-O` on
source enables ASDL and P8IR rewrites before the P8Code optimizer. `interpret`
is an alias for `run`; use `--host-intrinsics` with either to grant access
to the standard streams and clocks. `p8lint` runs the source checks and
Wetstone analysis without emitting an object. Warnings are advisory.

`native` also accepts
P8Code assembly (`.p8a`) and canonical objects (`.p8`); omit `-o` to print
the native assembly. Configure with `-DPASCALP8_BUILD_NATIVE=ON` to enable it.
See the [ArchML backend notes](PascalP8/native/README.md) for generator setup,
the supported native profile and linking.

Run `bin/p8cc --help` for the full command list.
