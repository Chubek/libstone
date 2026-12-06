# Native SLEIGH companion

This directory contains the C++17 companion behind `std.Sleigh`. It parses
Ghidra SLEIGH `.slaspec` and `.sinc` sources, including the Ghidra
preprocessor directives, into a normalized JSON architecture description.
The reference model is DomSLEIGH (`.info/domsleigh`); the grammar reference is
Ghidra's ANTLR grammar (`.info/ghidra-antlr`).

Build it from the repository root:

```sh
cmake -S cornerstone/LLSynth -B build/llsynth-native
cmake --build build/llsynth-native --target llsynth_sleigh --parallel
```

The shared library is named `libllsynth_sleigh.so` and installs
`SleighApi.h`. The C ABI returns thread-local UTF-8 strings; the JSON schema
is documented in [`docs/sleigh.md`](../../docs/sleigh.md).

The checked-in `bank/` directory is the Ghidra SLEIGH architecture bank. It is
test data, not part of the library build.
