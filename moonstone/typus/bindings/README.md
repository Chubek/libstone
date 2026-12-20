# Typus XBind bridge

Typus is a Python CLI, not a native library. This optional POSIX C11 bridge runs
it in a fresh `python3` process for each call. It does not modify Typus.
`typus.xbind` describes the C ABI for Tourchstone/XBind's Lua, Python and Ruby
emitters. The documented CLI script must be present at runtime.

Call `typus_run(script, command, book, arg1, arg2)` and then immediately copy
`typus_output()`. Use empty strings for unused arguments:

| Commands | Arguments after book |
| --- | --- |
| `check`, `emit`, `audit`, `document`, `typemap` | none |
| `normalize`, `infer`, `derive`, `typed-ir` | expression |
| `verify`, `subtype` | expression, expected type |

The return value is the child exit code, or -1 on bridge failure. Output combines
stdout and stderr, including the final newline. The borrowed output belongs to
the calling thread and is invalidated by that thread's next `typus_run`. It is
limited to 4 MiB; exceeding the limit returns -1 after draining the child.
Arguments are passed directly, never through a shell. Books and scripts are
trusted inputs. There is no timeout, sandbox, streaming interface, CLI option
support, persistent checker state, or cancellation. A hung child hangs the caller.
Output is C-string text; embedded NULs are not supported. The spawned Python
inherits the environment, working directory, and any non-close-on-exec
descriptors. The last output allocation is retained per calling thread.

## Generate and integrate

Build XBind as described in `tourchstone/xbind/README.md`, then from the repository
root, for example:

```sh
xb=/tmp/opencode/xbind-build/xbind
"$xb" --emit-check typus moonstone/typus/bindings > /tmp/opencode/typus-check.cpp
c++ -std=c++20 -fsyntax-only -Imoonstone/typus/bindings /tmp/opencode/typus-check.cpp
"$xb" --emit-python typus moonstone/typus/bindings > /tmp/opencode/typus-bind.cpp
cc -std=c11 -fPIC -Imoonstone/typus/bindings -c moonstone/typus/bindings/typus_bridge.c -o /tmp/opencode/typus-bridge.o
```

Compile and link the emitted C++ with `typus-bridge.o` and the selected DomBind
and language SDK, following the hello example in `tourchstone/xbind/MANUAL.md`.
Do not link this bridge into a sandbox expecting process isolation: the CLI can
read imports and the host environment. Run the independent boundary tests with
`python3 moonstone/typus/bindings/test_bridge.py -v`.

Run the generated Python and Ruby extension integration tests with
`XBIND=/path/to/xbind python3 moonstone/typus/bindings/test_xbind.py -v`.
The tests compile emitted C++20 with a C11/PIC bridge object, generate and use
the real DomBind C headers, and load the extensions. Python requires CPython
3.13 or newer with its development headers. Ruby requires its development
headers and a matching `pkg-config` entry (`ruby-MAJOR.MINOR` by default; set
`RUBY_PKG_CONFIG` to override, or `RUBY` to select the interpreter).

Both generators require Python's `tkinter` to load its matching Tcl/Tk runtime
libraries and initialize a Tcl interpreter, even on a headless machine.
`python3 -c 'import tkinter; print(tkinter.Tcl().eval("info patchlevel"))'`
checks the dependency. For a runtime staged outside the system paths on Linux,
set `LD_LIBRARY_PATH` to its shared library directory and `TCL_LIBRARY` to the
directory containing `init.tcl`.

To additionally test Lua, set `DOMLUABIND_INCLUDE` to
the parent directory of a generated `domluabind/capi.h`; Lua 5.4 development
files and `pkg-config` are required.
