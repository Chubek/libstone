# The `MuLL` command

`MuLL` launches a Python 3.9+ driver and a C++20 LibDSL worker.

## Build and install

From the repository root:

```sh
firestone/libdsl/mull/bin/MuLL -p -e 'return 6*7;'
cmake -S firestone/libdsl/mull -B build/mull
cmake --build build/mull --parallel 2
ctest --test-dir build/mull --output-on-failure
cmake --install build/mull --prefix "$HOME/.local"
```

The source launcher's first invocation builds the worker in
`$XDG_CACHE_HOME/firestone/mull` (default: `~/.cache/firestone/mull`). An explicit
build produces `build/mull/bin/MuLL`. The Firestone build also includes the
tool when `FIRESTONE_BUILD_MULL` is enabled. Installation places `MuLL` in
`bin`, the worker and driver in `libexec/mull`, and packages, rules and the
AMD64 catalog in `share/firestone/mull`, using the configured install directories.

Native execution currently targets **Linux x86-64, ELF, System V AMD64**. It
requires `cc` to assemble and a C++ linker driver. `MuLL --list-engines`
reports worker and native runtime availability.

## Run and inspect

```sh
MuLL -p -e 'return 6*7;'
MuLL -p app.mull -- input.txt -option
MuLL --check app.mull
MuLL --emit=graph app.mull > app.sexpr
MuLL --emit=mu3ac -O0 app.mull > app.mu3ac
MuLL -S -o app.s app.mull
MuLL -c -o app.o app.mull
MuLL --emit=exe -p -o app app.mull
MuLL --backend=x86-64 -p app.mull
```

`--emit` accepts `ast`, `graph`, `mu3ac`, `asm`, `obj`, and `exe`.
`--stop-after` accepts `parse`, `graph`, `mu3ac`, `assembly`, `object`, and
`link`. No compile-only stage executes the entry program or preloads packages.
`--check` still cannot resolve every late-bound name, import, or dynamic type.
Mu3AC output is an inspection format, not a separate source-input mode.

Without an emission option, the interpreter runs the source; the native backend
compiles a temporary executable and runs it. `--run` also runs an explicitly
emitted executable. `-p` prints the final value; otherwise only explicit program
output is written. Process success is zero, regardless of a numeric MuLL return.
`Args` is the immutable list of arguments following `--`, without the filename.
An input file named `-` reads stdin. Interactive mode is a persistent interpreter
with one complete program per line and `:quit` to exit.

`-O0` disables graph reduction. Validation and native instruction selection
still run. See [`../mu3ac/README.md`](../mu3ac/README.md) for the native ABI.

## Packages versus native libraries

`-I DIR` prepends a MuLL package root. Explicit roots precede nonempty `MULL_PATH`
entries and the installed stdlib root. `--no-default-paths` omits environment and
installation roots. `--no-stdlib` skips native base packages and the external
Firestone authoring helpers. The core `G` and [`FS` bindings](../native/firestone/README.md)
remain available.
`--load NAME` preloads a package at execution time. Native artifacts snapshot
these roots/preloads into their configuration; package files are not embedded
and must remain accessible at those paths. Compiled imported packages currently
use the host's existing interpreter and loader, including cached results and
script/native callbacks.

`-L DIR`, `-l NAME`, and `--link-object FILE` are **native linker** options, not
MuLL discovery roots. To expose a linked symbol to MuLL, explicitly declare its
narrow C ABI:

```c
/* custom.c */
double custom_square(double value) { return value * value; }
```

```sh
cc -c custom.c -o custom.o
ar rcs libcustom.a custom.o
MuLL --backend=x86-64 -L . -lcustom \
  --extern=Square=custom_square:1 -p -e 'return Square(7);'
```

For callbacks with strings, lists, records or functions, use the
[C embedding API](../capi/README.md) in a C host.

For shared libraries use `--rpath DIR` or the platform loader configuration.
Foreign functions return `double` and take exactly 0–8 `double` parameters.
C++ definitions need `extern "C"`; wrong signatures are unsafe. The binding
checks MuLL arity/numeric inputs/finite output but cannot infer C signatures.
No arbitrary structs, varargs, pointers, or cross-ABI exceptions are supported.

## Diagnostics and trusted configuration

`--help` lists all options, including resource budgets, `--rewrite-rules DIR`,
assembler/linker selection, and `--verbose` argument tracing.
Rules, linked libraries, compiler executables, and `--link-arg` are trusted inputs.
Commands are invoked as argument vectors, never shell command strings. Neither
execution backend is a sandbox or a wall-clock timeout.

The authoritative installed references are [`mull.1`](mull.1) and
[`mull.5`](mull.5); the latter is a single standard-library catalogue.
