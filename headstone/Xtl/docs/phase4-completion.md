# Extended runtime, native compiler and project tooling

Xtl now has an extended native runtime and a distinct upstream Tcl ABI lane.
The two are deliberately not interchangeable: their interpreter/object
representations, extension entry points and native compiler paths differ.
The following describes implemented behavior and remaining work, not a
claim that native Xtl is a complete Tcl 9.1 replacement.

## Tcl 9.1 and TclOO ABI lane

Build against a separately installed upstream Tcl 9.1 distribution:

```sh
cmake -S headstone/Xtl -B build/xtl91 \
  -DXTL_TCL91_COMPAT_ONLY=ON -DXTL_TCL91_ROOT=/opt/tcl9.1
cmake --build build/xtl91
ctest --test-dir build/xtl91 --output-on-failure
build/xtl91/xtlsh-tcl91 application.tcl
```

Set `XTL_BUILD_TCL91_COMPAT=ON` instead to build both executables.
The upstream headers, shared library and (for tests) stub library must
be installed; their locations can also be supplied explicitly with
`XTL_TCL91_INCLUDE_DIR`, `XTL_TCL91_LIBRARY` and
`XTL_TCL91_STUB_LIBRARY`. The real runtime initializes its upstream library
and exposes `xtl::reference-runtime`. The ABI fixture calls real Tcl and
TclOO stubs and loads in this executable. Do not mix it with native libxtl,
and do not expect native Xtl commands or the Xtl compiler in that lane.

Native Xtl remains source-compatible with a subset of Tcl's C API.
Its strict differential suite compares selected behavior, not all upstream
tests or extension binaries. The full native TclOO C API, inheritance,
mixins, filters, and method dispatch semantics remain incomplete.
The native OO library adds canonical `oo::class create` and
`oo::define` for basic classes, methods, constructors, destructors,
fields and method rename/delete. It rejects unsupported mutations and
leaves genuine upstream TclOO intact when sourced there.

## Native AOT and JIT

```sh
xtl-aot --script application.tcl -o application.c
cc application.c $(pkg-config --static --cflags --libs xtl) -o application
./application
```

Script AOT embeds parsed command/word/segment data and emits native C calls
to the prepared-command executor. It uses libxtl for Tcl semantics,
including dynamic command lookup, substitutions, proc definitions and
arbitrary eval. It is not a standalone optimizing whole-program compiler.
The old `xtl-aot -e` standalone integer mode is unchanged.

```tcl
xtl::jit enable 5
proc transform {x} {
    set y [expr {$x * 3}]
    return $y
}
for {set i 0} {$i < 20} {incr i} {transform $i}
puts [xtl::jit stats]
xtl::jit disable
```

The opt-in procedure tier (`XTL_USE_BASELINE_JIT`) emits W^X native code
on Linux x86-64, retains parsed command data, and dispatches through the
runtime without freezing replaceable commands. The existing Sandstone
arithmetic trace tier and Dynamo rewrites remain available. Arbitrary
dynamic code can fall back to the evaluator; full SSA optimization,
cross-platform machine code generation and broad benchmarks remain open.

## Stackful coroutines

```tcl
proc worker {} {
    set n [yield ready]
    return [expr {$n * 2}]
}
coroutine task worker
task 21
```

The runtime switches actual stacks (POSIX ucontext and Windows fibers),
preserves execution frames across nested yields, and supports
`yieldto`, `info coroutine`, nested independent coroutines, command deletion,
and suspended-stack cleanup on interpreter teardown. The Windows fiber
path requires platform verification. This is cooperative execution on one
thread, not parallel execution; arbitrary C extension code must respect
the interpreter's thread and lifetime constraints.

## Millstone binding generation

```sh
xtl-kbind --kernels millstone/kernels --xtl-include headstone/Xtl/include \
  --out /tmp/xtl-millstone --all -j 8
xtl-kbind --kernels millstone/kernels --xtl-include headstone/Xtl/include \
  --out /tmp/xtl-millstone --byte-pairs --build mulib-adler32.h
```

GCC's auxiliary declaration output drives wrapper generation, rather than
a regex over raw C syntax. Integral, floating-point, boolean and void
signatures are marshalled with range checks. Byte-pointer/length pairs
require explicit opt-in and review of the target function contract.
Generated packages contain binding C, a Tcl package index, and optionally
a compiled library. Add the output directory to `auto_path`.

`bindings.json` inventories generated and unsupported signatures and
compiler failures; use `--require-complete` to fail on uncovered discovered
signatures or headers. The inventory is not proof of semantic safety:
typedefs, structs, pointer lifetimes, callbacks, macro-only APIs, ownership
and platform-specific functions need explicit policies. Inspect wrappers
before using them. The generator does not yet cover every kernel, and
generation alone does not guarantee every wrapper links or runs.

## Parallel builds

`xtlbuild` accepts an argv-only JSON task DAG in `Xtlfile.json`:

```json
{
  "default": "app",
  "toolchain_id": "pinned-compiler-and-runtime-digest",
  "tasks": {
    "a": {"argv": ["cc", "-c", "a.c", "-o", "a.o"],
          "inputs": ["a.c"], "outputs": ["a.o"]},
    "b": {"argv": ["cc", "-c", "b.c", "-o", "b.o"],
          "inputs": ["b.c"], "outputs": ["b.o"]},
    "app": {"deps": ["a", "b"], "argv": ["cc", "a.o", "b.o", "-o", "app"],
            "inputs": ["a.o", "b.o"], "outputs": ["app"]}
  }
}
```

Run `xtlbuild -j 8` or `xtlbuild --plan`. Independent tasks run in parallel,
outputs must have unique producers and declared dependencies, and tasks
execute within staging directories. Content hashes key the local cache.
Strict mode requires working Linux bubblewrap namespaces, mounts system
tool/runtime roots read-only, isolates the network, and fails closed.
`--allow-host` is an explicit non-hermetic alternative. The caller must pin
the complete compiler/runtime contents in `toolchain_id` for reproducible
cache reuse across toolchain updates. Windows hermetic execution, remote
execution/caching, and integrated dependency solving are not implemented.

## Remote package repositories

An HTTPS index maps package names and exact versions to ZIP archives:

```json
{"packages":{"Example":{"1.0":{"url":"Example-1.0.zip","sha256":"<64 hex digits>"}}}}
```

Each archive has a root `pkgIndex.tcl`. Install via
`xtlrepo https://example.org/index.json Example 1.0 --store ./packages --lock example.lock.json`.
The archive hash must match; optionally pin the index itself with
`--index-sha256`. Only HTTPS is allowed except explicit local test
fixtures. The installer bounds archive size, rejects traversal, links,
special files, and ambiguous member names, and stages extraction before
publishing. Add the store to Xtl's `auto_path` to require its packages.
Packages execute code when loaded, so only trust repositories and package
authors you have vetted. Dependency resolution, registry authentication,
and signed metadata are future work.

## Windows

Native additions include UTF-16 file paths, basic `file` operations,
`pwd`, `cd`, package index discovery, fiber-based coroutines, and
build-system portability changes. The upstream compatibility executable
uses the upstream Windows Tcl APIs and Unicode arguments. Complete native
Windows channels, sockets, thread/notifier and encoding parity require
further implementation and a real Windows build/test matrix.

## Verification

The phase 4 tests cover stack suspension, nested calls, cancellation,
`yieldto`, JIT dispatch and coroutine interaction, basic OO mutation,
native script AOT, staged parallel builds and cache hits, package archive
verification and traversal rejection, and a compiled Millstone wrapper.
The upstream ABI test is separate. The full upstream Tcl suite and
Windows execution are not claimed. Strict bubblewrap isolation requires a
host that allows namespace creation; an environment that blocks that
capability cannot verify the isolated execution path.
