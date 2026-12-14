# Phase 3 incremental implementation series

These patches are deliberately scoped; they do not establish Tcl 9.1 conformance.

1. `concat`, `time`, regression test registration.
2. C API argument validation and command metadata guard invalidation, checked FFI numeric/pointer handling. Full binary stubs ABI remains open.
3. Guarded canonical integer and unary-literal lowering; proc body identity check. Whole-script guarded control-flow lowering remains open.
4. CFG dominance verifier and conservative decimal constant folding. Branch optimization and typed SSA remain open.
5. `xtl-aot` emits standalone checked C for decimal integer expressions, with positional variables. Native overflow/noncanonical values are explicitly rejected, not silently coerced. General Tcl AOT, JIT expansion and additional architectures remain open.
6. Snapshot evaluation source and harden object formatting/length conversion. Object graph tracing remains open.
7. Blocking POSIX TCP clients and channel readiness/half-close. Async connect, server sockets and Windows parity remain open.
8. Opt-in `xtl::oo` class subset and explicit-state generators. Inheritance, filters, mixins, TclOO C API and true stackful Tcl coroutines remain open.
9. Optional checked Millstone graph package. This is a handwritten adapter, not general YKB-generated binding coverage.
10. Strict versioned differential runner, optional upstream suite runner, microbenchmarks. No upstream conformance score is asserted without running the tests.

## Build and regression

```
cmake -S cornerstone/Xtl -B build/xtl -DBUILD_TESTING=ON \
  -DXTL_PHASE3_REFERENCE_TCLSH=/absolute/path/to/tcl9.1/tclsh
cmake --build build/xtl -j
ctest --test-dir build/xtl --output-on-failure
```

Run the differential runner explicitly with `--upstream-all /path/to/tcl/tests/all.tcl`
for upstream results. This executes trusted scripts with process permissions.
The report distinguishes blocked reference setup from failed and passing tests.

```
python3 cornerstone/Xtl/benchmarks/compare.py --xtl build/xtl/xtlsh --reference /path/to/tclsh
build/xtl/xtl-aot -e '$x*2+$y' -o /tmp/affine.c
cc -std=c17 /tmp/affine.c -o /tmp/affine
/tmp/affine 20 2
```

Source `library/oo-subset.tcl` and `library/generator.tcl` explicitly for the
optional scripting extensions. Their interfaces are not represented as full TclOO.
