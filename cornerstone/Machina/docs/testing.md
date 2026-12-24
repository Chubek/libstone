# Release test record

Validated on Linux x86-64, GCC/G++ 14.2.0, GNU Make and POSIX dynamic loading.

- Clean build with -Wall -Wextra -Wpedantic: passed, zero compiler warnings.
- C++ test program: 93 assertions passed.
- C99 embedding ABI integration: passed using static and shared libraries.
- CLI integration: spec checking, ISA derivation, AST, bytecode build, verification,
  round-trip assembly, native source export, execution, differential tests,
  profiling, register-machine example: passed.
- AddressSanitizer and UndefinedBehaviorSanitizer on host C++ implementation:
  93 assertions and C ABI tests passed with leak detection disabled. LeakSanitizer
  itself could not run in the ptrace-constrained test environment. Generated
  native modules used the normal host compiler flags and were not instrumented.
- Deterministically seeded arithmetic differential test: passed.
- Example results: Calc=9, While=5050, Register=48.
- Adaptive execution for While: 10 reference, 20 baseline and 1289 optimized
  VM steps (1319 total).
- Adaptive execution for Register: 1 reference, 2 baseline and 2 optimized steps.

Reproduce the primary suite with:

```sh
make clean
make -j4 test
```

The test suite includes division-by-zero and bounds traps, explicit traps,
branch-specific terminators, eager effects, wrapping integer edge cases,
static stack-effect and bytecode consistency errors, malformed images,
fuel yielding, and reference/native switching. Tests do not constitute a formal
proof, exhaustive conformance suite or performance benchmark.
