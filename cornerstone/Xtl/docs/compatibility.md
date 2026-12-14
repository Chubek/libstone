# Tcl 9 compatibility

Xtl targets Tcl 9.1 semantics. Build and compare it with a local Tcl checkout:

```sh
cmake -S cornerstone/Xtl -B build/xtl
cmake --build build/xtl
TCLSH="$HOME/tcl/unix/tclsh" ctest --test-dir build/xtl --output-on-failure
```

The script runtime implements Tcl command parsing and substitution, procedure
frames, namespaces, arrays and traces, control flow, list/string/dictionary
operations, and packages registered explicitly or via `package ifneeded`.
Expressions support arbitrary-precision integers, floating point, Tcl math
functions, and lazy substitution in conditional branches.

Extensions can include Xtl's `tcl.h` and link to `libxtl` or the CMake target
`Xtl::xtl`. The headers expose a Tcl 9 **source** API, including `Tcl_Size`,
interpreter and command lifecycle, evaluation and results, variables, strings,
byte arrays, lists, dictionaries, numeric conversions, allocators, hash tables,
packages, and timer/idle/event queues. Xtl uses its own interpreter and object
representations. It does not expose Tcl's binary extension stubs ABI.

In the shell, `xtlsh script.tcl args...` sets `argv`, `argc`, `argv0` and
`tcl_interactive`. Interactive POSIX builds use TTyPack by default.
`-DXTL_USE_TTYPACK=OFF` selects the isocline backend if enabled.
`-B` selects the basic REPL, and redirected stdin remains usable without a TTY.
See [the shell guide](xtlsh.md) for editor controls, configuration, and IPC.

`tcl2c` emits C source that evaluates a script through `xtl.h`. Build that
source against an installed Xtl with `cc prog.c $(pkg-config --static --cflags --libs xtl)`.

Compatibility is incomplete. Channel and filesystem coverage, notifier and
cross-thread APIs, package-index discovery, and the full command and C API
inventories in `man/` remain open. The differential tests compare selected
results and completion classes; exact error messages and stack metadata can
differ.
