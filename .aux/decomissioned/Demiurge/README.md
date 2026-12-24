# Demiurge

Demiurge also supports a [structured, multi-paradigm synthesis frontend](STRUCTURED.md) for statically typed imperative, functional and object-oriented programs, with SyGuS/SMT contracts and native C11, Python and MLVM output. The original graph DSL described below remains supported.

Demiurge synthesizes programs from typed dataflow graphs. The default
backend targets the demiurge.graph.v1 dialect on Novostone MLVM.
Specify exact connections, leave ports open for search, request a conversion
chain or give examples of a reduction. Profiles supply capabilities and
libraries supply typed operations. One graph can drive multiple interfaces.

## Build and run

From `cornerstone/Demiurge`, use a C++20 compiler, Make, Perl 5.20+ with core
modules, and Python 3.9+. Keep NeoTMG, Firestone, Headstone CCAMR and Novostone MLVM in their repository
locations. No CPAN or pip packages are needed.

    make test
    bin/demiurge examples/list.dem -o build/dls
    build/dls -ar --path examples
    bin/demiurge examples/counter.dem -o build/counter
    build/counter --ui tui
    build/counter --batch --step 5 --press Increase
    bin/demiurge examples/library.dem -o build/scores.py
    PYTHONPATH=build python3 -c 'import scores; print(scores.run(scores=[1,-2,3]))'

Default executables use Python and build/libdemiurge.so. Override the
runtime location with LDEMIURGE. Use --emit python for direct Python output.
See the [SDK guide](SDK/README.md) for CCAMR specifications, library and
synthesis extensions, custom backends and the C ABI.

    bin/demiurge examples/ls.lua -o build/ls
    bin/demiurge --plugin examples/affine.lua examples/calibrate.dem -o build/cal
    build/cal -7

Interactive modes also require Tk
and a display for GUI, or curses and a terminal for TUI. Use arrows or j/k,
Enter and q in the TUI. GUI is the default when both are available.

## An example

```
program dls "List directory entries"
use CLI Unix
import Lists
option path "." "Directory to list"
flag all "-a" "--all" "Include hidden names"
flag reverse "-r" "--reverse" "Sort descending"
let entries entries path all
let result order entries reverse
emit result
```

This small ls-style tool handles one directory. It sorts names and prints one
per line. It omits dot-prefixed entries by default. It does not emulate every
POSIX ls option.

## Source language

Write one declaration per line. Use JSON double-quoted UTF-8 strings, signed
decimal integers (up to 15 digits in source), true and false. A # starts a
comment outside a string. Names use ASCII letters, digits and underscores,
starting with a letter or underscore. Operator names may also be dotted.
Use earlier values as inputs. An application must have a program declaration
and at least one emit or opcode.

| Declaration | Effect |
| --- | --- |
| `program name "description"` | Names the program. Description is optional. |
| `use CLI Unix`, `import Text Lists` | Compose profiles and import libraries. |
| `arg x Int "help"` | Required positional Text, Int, Lines or Ints. Lists take one or more arguments. |
| `option n 10 "help"`, `field n 10 "label"` | Text or Int inferred from default, settable with --n. Fields are editable. |
| `flag all "-a" "--all" "help"` | Boolean switch, initially false. |
| `const k 3` | Bind a scalar literal. |
| `let x add n 1` | Apply an operator to typed values, literals or open ports. |
| `filter xs positive numbers` | Keep elements satisfying a unary predicate. |
| `map ys square xs` | Transform a Lines or Ints collection into Lines or Ints. |
| `fold n add ys zero` | Left fold with a named seed and a binary operator. |
| `ensure ok "message"` | Check a Bool as soon as its producer runs. |
| `button "Add" fieldName newValue` | Replace a field with a same-typed value computed from the current state. |
| `synth x method args` | Bind the result of an SDK synthesis method. |
| `emit x y` | Emit values in order. Lists print one item per line. |
| `opcode plus add` | Define an instruction of an IR machine. |

All live computations, including button sources, run on each evaluation.
Keep interactive graphs free of blocking reads. Unreachable expressions can
be eliminated. Inputs, contract conditions, button dependencies and outputs
are retained. Type checks run on declared edges at compile time and on
computed results at runtime.

## How synthesis works

The compiler uses NeoTMG's SDK to compile `src/declaration.nt` and register
ordered artifact passes. The HIR pass links declarations and types ports.
The MIR pass generates MuLL calls, executes them in LibDSL's embedded runtime
and reads the witnesses from LibSynth. LIR schedules live computations,
separating interface inputs from operations. MLVM parses, lowers, verifies and serializes the
execution schedule. The host generator checks the executable syntax. Inspect intermediate artifacts with
`bin/demiurge --emit STAGE examples/discover.dem` using ast, hir, mull, mir,
lir, dot, schedule, semantic, mlvm, python or check. The check target runs through code generation
without writing output. Pipe mull output into build/engine to replay search.
DOT output describes scheduled data dependencies.

* **Wiring** uses ComponentSynth. Each ? ranges over earlier compatible
  slots, newest first, including earlier literal nodes. `distinct answer`
  requires pairwise different source slots for that operation. MuLL checks
  type compatibility and the generated constraint over complete choices.
  In discover.dem the first candidate uses the same slot twice. The second
  computes second minus first. Distinct slots may hold equal values.
* **Planning** uses BottomUpEnumeration. Given
  `derive result Int from data via strings sum numbers words`, a Text input
  reaches Int through words, numbers and sum. Each unary step costs one.
  Type determines search identity. Equal types admit an empty path and
  ties follow palette order. Use an explicit let for a specific conversion.
* **Learning** uses SequenceSynth. Write
  `learn total "[[[1,2,-3],5],[[-4,2],4],[[3,4],25]]" values` for an Ints
  input. Each training row pairs a vector with an expected integer.
  Candidate filters are all, positive, negative, even and odd. Maps are
  identity, square, absolute value and negation. Folds sum or count starting
  at zero. Training vectors allow up to 10,000 elements of magnitude at
  most 100,000 and targets up to 10^14 in magnitude.

Search is finite. The first accepted candidate satisfies the given constraints
or examples. Unseen inputs may require more examples. The MIR records search
counts and the selected implementation. The default candidate budget is
100,000 per search. Set --budget from 1 through 10,000,000. LibSynth also
limits work and steps. Exhausting a budget and finding no solution produce
separate diagnostics.

## Profiles, libraries and extensions

| Profile | Facilities |
| --- | --- |
| CLI | argparse options, flags and positional values |
| Unix | Files and Streams, including paths, globbing, environment and stdin |
| Filter | CLI, Unix, Text and Lists combined |
| GUI, TUI | Tk widgets or curses menus with shared fields and events |
| Library | Adds a Python run(**inputs) API returning a list of output values |
| IR | A separate typed instruction interpreter with Math and Logic loaded |

Demiurge ships [39 standard libraries](std/README.md) with 231 typed
operators. Each .dlib file gives the signatures and implementations.
The six value types are Text, Int, Bool, Lines (list of strings), Ints
(list of integers) and Json.

For a filter combining Unicode normalization, case folding, frequency
ranking and HTML escaping, try [report.dem](examples/report.dem).

    bin/demiurge examples/report.dem -o build/report
    printf '%s\n' Tea Coffee TEA | build/report --limit 1

This prints `<ul><li>tea</li></ul>`. The generated program carries the
helpers its operations need and uses the shared runtime by default.

Resolve modules by name from the source directory, then each -I directory,
then profiles and std. Repeated dependencies load once. Cycles, conflicting
operators and unsatisfied requirements are errors. A local Dashboard.dprof
can contain these declarations.

```
use GUI TUI
import Metrics
provide dashboard
```

A sibling Metrics.dlib can provide the following operation.

```
require dashboard
operator metrics.double Int -> Int "a0 * 2"
```

Use `use Dashboard` and `let next metrics.double value`. Operators can also be
declared in application sources. Implementations are trusted Python expressions
with positional operands a0, a1 and so on. The generated prelude provides
standard modules including math, re, json, csv, itertools and pathlib.Path.
Only run programs generated from trusted sources and module directories.
Profiles combine existing capabilities. Use SDK backend registrations to add output languages.

## Defining an intermediate language

    bin/demiurge examples/machine.dem -o build/tiny
    build/tiny --schema
    printf '%s\n' '[["a","plus",1,2],["b","times",{"ref":"a"},14]]' | build/tiny

The machine reads a JSON array from a file or stdin. Each instruction is an
array of destination, opcode and operands. A single-key object with key ref
denotes an earlier destination. All other operands are literals. Each name
is defined once. The verifier checks the entire straight-line program for
arity, type, reference order and uniqueness before execution. Use --check
to print the type environment without evaluation. Normal execution prints
the resulting environment, including b = 42 above. The generated Python
module also exports ISA, verify and execute. Control flow and memory
semantics are outside this instruction format.
