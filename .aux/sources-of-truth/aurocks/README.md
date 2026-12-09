# Aurocks

Aurocks is a scannerless GLR parser generator for the Tome of Programming
Language Development. It compiles a `.g` grammar to m4 data, then expands
that data through a target profile into a GLR parser. The generator is
C11; the profiles are C, C++, Go, Free Pascal, and Python.

The executable contract is [DESIGN.md](DESIGN.md). The book appendix
`../tome-aurocks.ltx` walks through the implementation chapter by chapter.

## Build

```sh
cd aurocks
make
make test
make examples
```

The generator is written to `../build/aurocks/aurock`. Generated parsers
and test binaries also live below `../build/aurocks/`; nothing generated
is written into the source tree.

## Run

```sh
# Emit the language-neutral m4 data.
../build/aurocks/aurock examples/calc.g -o /tmp/calc.m4

# Expand through a profile.
../build/aurocks/aurock -P C -I profiles examples/calc.g -o /tmp/calc.c
../build/aurocks/aurock -P Python -I profiles examples/calc.g -o /tmp/calc.py
```

The expansion is equivalent to:

```sh
m4 -P profiles/C.m4 /tmp/calc.m4 > /tmp/calc.c
```

The profile must be read first: it defines `AUROCK_EMIT`, and the data
file ends by calling that macro.

## Grammar shape

```text
%name Calc
%terminal NUM /[0-9]+/
%terminal ID  /[A-Za-z_][A-Za-z0-9_]*/
%ignore /[ \t\r\n]+/
%start expr
%%
expr : expr "+" term | term ;
term : term "*" atom | atom ;
atom : NUM | ID | "(" expr ")" ;
```

Terminals are regular expressions over bytes. At each position the
runtime keeps every accepting length, so `"if"` and an identifier can
both match the same prefix; the GLR driver chooses the path the grammar
needs. `%ignore` is an optional layout scanner applied between terminals.

## Profiles

| Profile | Output | Value type | Callback shape |
| --- | --- | --- | --- |
| `C.m4` | `parser.c` | `long long` | C function pointers and `void *user` |
| `C++.m4` | `parser.cpp` | `long long` | `std::function` |
| `Go.m4` | `parser.go` | `int64` | function fields on `Parser` |
| `Pascal.m4` | `AurockParser.pas` | `Int64` | global function pointers |
| `Python.m4` | `parser.py` | `int` | bound callables |

The generated parser exposes a rule callback (rule number and child
values) and a leaf callback (terminal number and source slice). Grammars
therefore stay language-neutral. See `drivers/` for one small driver per
profile.

## Tests

`make test` runs `tests/run.sh`. The runner checks the m4 data, the C
profile, the ambiguity count on `examples/ambig.g`, a scanner built from
the same terminal DFAs, and every available profile. C is mandatory.
C++, Python, Free Pascal, and Go are exercised when their toolchains are
present. If a distribution installs the Go tools under `/usr/lib/go` while
`go env GOROOT` points elsewhere, the runner sets `GOROOT=/usr/lib/go`
for the test.

The test suite covers:

- deterministic arithmetic: `1+2*3`, `(1+2)*3`, `10/2-3`;
- the expected two trees for `1+2*3` under `ambig.g`;
- a rejected input `1+`;
- profile metadata and parser construction;
- a scanner that reuses `aurock_matches` and `aurock_skip_ignore`;
- the Go parser, compiled and run when the Go toolchain is complete.

## Layout

```text
include/aurocks.h      shared declarations
src/grammar.c          .g reader and symbol resolution
src/regex.c            regex AST, Thompson NFA, subset-construction DFA
src/lr.c               LR(0) states, FIRST/FOLLOW, SLR actions and gotos
src/emit_m4.c          integer-only m4 data emitter
src/main.c             command line, m4 invocation
profiles/              C, C++, Go, Pascal, Python templates
examples/              calc.g and the ambiguous expression grammar
drivers/               small per-profile test drivers and a scanner
tests/run.sh           regression runner
chapters/              the book appendix's chapter bodies
```

## Limits

The tables are SLR(1), not canonical LR(1). Conflicts are retained for
GLR exploration, so an ambiguity count can be larger than a canonical
LR(1) construction would report. Forest evaluation chooses the first
alternative and reports the number of trees; it does not implement
precedence or associativity declarations. A nullable unit cycle in the
forest is detected and reported as a failed semantic evaluation.
