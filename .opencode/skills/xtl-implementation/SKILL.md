---
name: xtl-implementation
description: Implement, fix, or audit Xtl script-level built-in commands and Tcl 9 C APIs from the .n and .3 manual pages in cornerstone/Xtl/man. Use for native registration, source compatibility, and differential tests against a local Tcl checkout.
---

# Implement Xtl from Tcl manual pages

Work from the libstone root and read applicable `AGENTS.md` files. Paths below
are relative to `cornerstone/Xtl/` unless shown from the root. Keep the change
to the requested commands, subcommands, or functions and their prerequisites.
For an audit, inspect and report coverage without changing the runtime.

## Resolve the contract

1. Use `man/*.n` for script commands and `man/*.3` for C APIs. Look up the
   exact spelling, namespace, and section. When the filename is abbreviated
   or the requested name has no matching file, search the page text:
   `rg -n -F -g '*.3' -- 'Tcl_ListObjIndex' cornerstone/Xtl/man`.
   Confirm the name in `NAME` and `SYNOPSIS`; a `SEE ALSO` mention alone is
   insufficient. For example, `lindex.n` documents the script command and
   `ListObj.3` documents `Tcl_ListObjIndex` and related functions.
2. Resolve a symlink or `.so` alias to the defining page if present;
   `.so man.macros` just loads formatting macros. Read the source, or render
   from the manual directory so that its includes resolve:
   `(cd cornerstone/Xtl/man && groff -Tutf8 -man ListObj.3)`.
   A shared page can document several distinct functions or command spellings.
   Record which names are in scope and whether they are aliases, variants, or
   separate entry points. Don't infer a runtime alias from a shared page.
3. Extract each applicable signature or argument form, defaults, units,
   sentinel values, result and completion codes, error precedence, side
   effects, and lifetime rules. Include callback timing and reentrancy,
   output-parameter behavior on failure, and platform constraints where
   documented. Consult cross-referenced pages for dependencies. Use
   `docs/compatibility.md` for the Tcl 9.1 target; check the current source
   and probes for actual coverage. A declaration, registration, or passing
   happy-path test does not establish full implementation.

## Wire into Xtl

- **Script commands:** Start at `src/runtime/interp.c` and trace
  `Xtl_RegisterBuiltins`. The wrapper in `src/interop/ffi.c` calls the base
  registrar in `src/runtime/builtins.c` (renamed by `CMakeLists.txt`).
  Register with `Xtl_CreateObjCommand` in the owning initializer, e.g.
  `src/runtime/commands/list.c` for list commands. Scope-related commands
  may live in `src/runtime/frame.c`, `variable.c`, `namespace.c`, or
  `command.c`. Check existing registrations and any scripts in `library/`
  before adding a name; a procedure defined by an explicitly sourced file
  is not a built-in in a fresh interpreter. Verify the documented spelling
  and invocation through a fresh interpreter, including any aliases in scope.
- **C APIs:** Trace the public declaration or macro in `include/tcl.h` (or
  the relevant installed companion header) to `src/interop/tcl_compat.c`
  or a topic module such as `tcl_util.c`, `tcl_event.c`, `tcl_package.c`,
  or `tcl_hash.c`. Match callback typedefs, constness, return types,
  parameter direction, and status values to the contract. Reuse an existing
  implementation behind compatibility wrappers when their semantics agree.
  Use `include/xtl.h` for native Xtl interfaces. Wire new source files into
  `CMakeLists.txt` if needed. The public Tcl interface is source compatible
  within its implemented scope; it does not promise Tcl's binary stubs ABI.
- **Shared semantics:** Inspect `src/runtime/internal.h` and the owning
  runtime files. Reuse value conversion and copy-on-write, list/index and
  dictionary handling, variable/trace and namespace operations, evaluation,
  result/completion handling, and event queues where their contracts fit.
  Preserve scope, reentrant callbacks, and error state; don't replace a
  missing service with a successful no-op. IL calls share runtime evaluation;
  check `src/compiler/` and `src/vm/` for specialized paths and verify
  `Xtl_EvalIL` when a change affects those paths.
- **Sizes and ownership:** Use `Tcl_Size` where Tcl 9 specifies it, retaining
  `int` in legacy signatures such as `Tcl_ObjCmdProc` (`Tcl_ObjCmdProc2`
  takes `Tcl_Size`). Validate negative sentinels, narrowing to native `int`,
  and allocation arithmetic before casting. Distinguish byte lengths,
  character indices, and element counts. Test embedded NUL when supported;
  don't substitute `strlen` for an explicit length. Read
  `docs/values-and-ownership.md`: Xtl constructors return an owned reference;
  Tcl constructors and `Tcl_DuplicateObj` return refcount-zero objects.
  Track borrowed elements and buffers, shared-object mutation, retained
  results, and cleanup on failure. Match allocation and release families
  (`Tcl_Alloc`/`Tcl_Free`, internal `dt_*`); `Tcl_Preserve`/`Tcl_Release`
  are separate from object reference counting.

## Test against Tcl and Xtl

Add focused regressions to the existing suites. Use `tests/commands/` and
`tests/test_basic.c` for script behavior, and the relevant
`tests/test_tcl_*.c` or `tests/test_compat.c` for C API behavior. Register new
test targets or script cases in `tests/CMakeLists.txt` as needed. C tests
must exercise Xtl's own public headers and link against `xtl`. Cover the
documented variants and their meaningful error/boundary cases, including
state after failure, result lifetime, and callback order where applicable.

From the libstone root, use a fresh out-of-tree build directory:

```sh
build=$(mktemp -d "${TMPDIR:-/tmp}/xtl-check.XXXXXX")
cmake -S cornerstone/Xtl -B "$build" -DBUILD_TESTING=ON
cmake --build "$build"
printf '%s\n' 'puts [info patchlevel]' | "$HOME/tcl/unix/tclsh"
TCLSH="$HOME/tcl/unix/tclsh" ctest --test-dir "$build" --output-on-failure
```

Verify that the reference shell really comes from `$HOME/tcl` and matches the
target version. Use its actual binary path if different; if no matching
binary is built, use that checkout's build instructions or report the
comparison as unavailable. Record the reference patchlevel and checkout
revision. Use upstream headers, docs, and tests to clarify behavior. Run
upstream only as a separate oracle process; never link `libtcl` into Xtl or
its tests, or import Tcl's implementation. For C-only behavior that cannot
be observed from a script, compare an Xtl consumer probe with a standalone
probe built and run against upstream outside the Xtl build.

`tests/test_differential.c` runs scripts with `Xtl_Eval` and a separate
`tclsh`, comparing single-line success values and success/non-success.
Add suitable cases there. For exact completion codes/options, multiline or
binary output, or ordered side effects, use focused probes with an explicit
comparison format, such as a `catch` result and a hex-encoded byte payload.
Distinguish harness errors and skipped comparisons from passes. Check the
focused tests first, then the full CTest suite. Report the exact pages and
entry points changed, test results, and any verified deviations or missing
prerequisites.
