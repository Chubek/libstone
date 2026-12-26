# Assurance and testing

Run the release checks from `cornerstone/Machina`:

```sh
make clean
make -j4 test
```

The suite covers:

- Grammar and lowering: wildcard matching and AST shape, invalid specifications,
  source diagnostics, and symbolic slot operands.
- Bytecode: stack and control-flow verification, text and binary round trips,
  bounds checks, and malformed, truncated, or incompatible images.
- Execution: reference, baseline, and optimized results, including the complete
  state through yields, tier switches, and traps. The suite also checks seeded
  arithmetic and the order of effects before a trap.
- Embedding and tools: one C99 consumer linked both statically and dynamically,
  plus CLI checks for diagnostics, versioning, profiling, and native source export.

The bundled examples should return Calc=9, While=5050, and Register=48.
The While example uses 10 reference, 20 baseline, and 1,289 optimized steps.

On Linux x86-64, GCC 16.2.1 and Clang 23.1.5 each passed 129 C++ assertions,
both C99 linkage checks, and CLI integration. A staged installation also
passed static and shared C99 consumer checks and adaptive execution of While.

## Sanitizer run

An alternate build directory keeps the normal artifacts intact. With a Clang
installation that supplies AddressSanitizer and UndefinedBehaviorSanitizer,
use a compiler wrapper so both the host and generated native modules are
instrumented:

```sh
mkdir -p build/assurance
cat > build/assurance/native-clang <<'EOF'
#!/bin/sh
exec clang++ -fsanitize=address,undefined -fno-omit-frame-pointer "$@"
EOF
chmod +x build/assurance/native-clang
export MACHINA_CXX="$PWD/build/assurance/native-clang"
export MACHINA_TEST_CXX="$MACHINA_CXX"
export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1
export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
san="-fsanitize=address,undefined -fno-omit-frame-pointer"
warnings="-Wall -Wextra -Wpedantic -Werror"
make -j2 test BUILD_DIR=build/assurance/bin CC=clang CXX=clang++ \
  CFLAGS="-std=c99 -O1 -g $warnings $san" \
  CXXFLAGS="-std=c++17 -O1 -g -fPIC $warnings $san" \
  LDFLAGS="-fsanitize=address,undefined"
```

The release and sanitizer runs are regression checks; they do not prove
equivalence for every MachDL program.
