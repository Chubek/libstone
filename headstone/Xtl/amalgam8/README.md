# Xtl script packager using Amalgam8

`xtl-am8-pack` embeds a script's bytes in an Amalgam8-generated C++ launcher.
The launcher creates an Xtl interpreter and calls `Xtl_EvalEx`; it does not
compile Tcl to native code or change Xtl's evaluation semantics. It needs Xtl's
headers, library and transitive dependencies at compile/link time.

From the repository root:

```sh
cmake -S headstone/Xtl/amalgam8 -B build/xtl-am8
cmake --build build/xtl-am8
build/xtl-am8/xtl-am8-pack script.tcl -o launcher.cpp
```

Compile `launcher.cpp` as C++ and link it to an Xtl build, for example via an
installed `Xtl::xtl` CMake target. The generated program initializes `argv`,
`argc`, `argv0` (the executable path) and `tcl_interactive` as a noninteractive
Xtl shell does. Script output goes to the normal channels; a non-OK result
prints an error and exits 1. No result is printed on success.

This is an opt-in packaging tool, not a replacement for `xtlsh` or `source`.
The original filename is not retained: scripts depending on their source file
identity, relative file locations, shell initialization, or the original
script path in `argv0` need a different launcher. Script arguments are passed
unchanged. The input is limited to 128 KiB and NUL is rejected. It is embedded
as data, not interpolated into C or Amalgam8 syntax; Tcl executes at runtime,
with all the authority of the process. No validation or sandbox is implied.
Output publication is atomic on POSIX and does not overwrite the input.
