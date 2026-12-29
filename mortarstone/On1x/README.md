# SysML

SysML is the worked language of the Grand Tutorial: an ML-family,
expression-oriented language for systems programming. The executable
reference is built in C11 mode with GCC or Clang (the evaluator uses their
checked-arithmetic builtins). It currently implements the lexer, parser,
AST, Hindley--Milner type checker, tree-walking evaluator, primitive memory
operations, and command-line driver. The bytecode VM, C emitter, module
loader, and self-hosting path are tutorial designs, not working
implementations here.

## Build

```sh
cmake --preset mortarstone
cmake --build --preset mortarstone
ctest --preset mortarstone
```

Run these commands from the Libstone root. The executable is
`build/presets/mortarstone/mortarstone/On1x/sysml`. To build On1x directly,
configure with `cmake -S mortarstone/On1x -B build/on1x`, then build that
directory and run `ctest --test-dir build/on1x`.

The build requires CMake and a C compiler as described above. The tests
use a POSIX shell and standard utilities. The project needs no network
access or parser generator. The build compiles the frontend, checker,
evaluator, and optimizer tests with the same compiler and flags as `sysml`;
CTest invokes them through `tests/run.sh`.

## Run

```sh
sysml=build/presets/mortarstone/mortarstone/On1x/sysml
"$sysml" mortarstone/On1x/examples/factorial.sysml
"$sysml" --dump-ast mortarstone/On1x/examples/factorial.sysml
"$sysml" --check mortarstone/On1x/examples/factorial.sysml
"$sysml" mortarstone/On1x/examples/capstone.sysml
"$sysml" --help
```

The factorial program prints `120` and exits 0. The capstone prints `42`
on two lines and exits 0. `--dump-ast` prints a deterministic syntax tree
without executing the program. `--check` parses and type-checks, prints
nothing on success, and does not execute; it rejects unbound names and type
mismatches. Default execution parses, type-checks, and interprets. Type
annotations are constraints on inference, not comments.

Select at most one mode and exactly one source file. Use `--` before a
filename beginning with `-`. `--version` prints `sysml 0.1`.
`--emit-c` and `--vm` always print an unavailable-backend diagnostic to
stderr and exit 2 before reading the file; they produce no stdout output.
They never fall back to the interpreter. Argument errors also exit 2;
file, frontend, and detected runtime errors exit 1. Successful execution
returns the integer from `main` (use 0 through 255 for shell statuses), or
0 for unit. Thus a nonzero status can also be a program's intended result.

The tests cover frontend invariants, standalone type inference, evaluator
regressions, literal folding, all five runnable smoke examples,
the scope fixture, AST stability, static checking, diagnostics,
backend rejection, argument handling, and process statuses. There are no
VM/C differential tests because those backends are absent.
`frontend-scope.sysml` prints `20` and intentionally returns 11 to demonstrate
lexical capture.

The interpreter supports recursion, lexical closures, tuples, constructors
and constructor matches, loops, and the builtins listed in `DESIGN.md`.
`extern fn` declarations are parsed; only the installed builtins can be
called without a user definition. There is no general foreign-function
linker, module loader, trace mode, VM, C emitter, or self-hosted compiler.
Detected runtime errors include a source location where available;
entry-point failures may use `line 0:0`. Memory primitives are unsafe:
`load`/`store` access an eight-byte cell without bounds or lifetime checks.
Invalid pointer use can crash the host process. Runtime bookkeeping is not
reclaimed during execution; there is no garbage collector.

## Layout

`DESIGN.md` is the shared contract. `include/sysml.h` publishes tokens,
spans, AST, declarations, and parsing APIs. `src/` contains the frontend,
interpreter, and driver. `chapters/` contains the thirty tutorial chapter
bodies; the root `tome-sysml.ltx` supplies their chapter titles and labels.

The reference implementation is deliberately small. Unsupported backend
modes fail explicitly. The capstone status table separates runnable code
from proposed extensions; the limitations above apply to that runnable
subset.
