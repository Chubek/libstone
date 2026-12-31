# P8CC

P8CC is the Mortarstone Pascal P8 toolchain namespace.

- [P8Code](P8Code/README.md): portable typed stack IR, codefile codec,
  verifier, Dynamo bridge and reference evaluator.
- [Pascal-P8](PascalP8/README.md): Pascal source dialect, typed compiler,
  high-level constructs mapped to P8Code, source CLI and C/C++ SDK.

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
bin/p8cc compile -O PascalP8/examples/arithmetic.p8pas -o arithmetic.p8
bin/p8cc run arithmetic.p8
bin/p8cc disassemble arithmetic.p8
bin/p8cc optimize arithmetic.p8 -o smaller.p8
bin/p8cc native -O PascalP8/examples/arithmetic.p8pas -o arithmetic.s
```

`check`, `run`, `disassemble`, `optimize`, `normalize` and `native` recognize
`.p8pas` and `.pas` as Pascal source. For Pascal source, the driver accepts
`--repair`, `--diagnostics=json` and `--trace-pipeline`. `native` also accepts
P8Code assembly (`.p8a`) and canonical objects (`.p8`); omit `-o` to print
the native assembly. Configure with `-DPASCALP8_BUILD_NATIVE=ON` to enable it.
See the [ArchML backend notes](PascalP8/native/README.md) for generator setup,
the supported native profile and linking.

Run `bin/p8cc --help` for the full command list.
