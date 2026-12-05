# Tilly

Tilly programs import named libraries and combine their qualified forms. The
first pass provides a generated frontend, module and symbol-pack resolution,
procedure checking, PEG elaboration, and a runner for the markup-processing
subset used in `examples/MD2HTML.tly`.

## Build and try it

From this directory, with Perl, Make, a C11 compiler and a C++20 compiler:

```sh
make -j4
make test
printf '# Hello\n' > heading.md
build/tilly check examples/Heading.tly
build/tilly run examples/Heading.tly heading heading.md
# <h1>Hello</h1>
build/tilly run examples/MD2HTML.tly parseMarkdown heading.md
```

A standalone CMake build is also configured here. From the repository root,
select Tilly with `-DLIBSTONE_BUILD_TILLY=ON`; set
`-DLIBSTONE_BUILD_COMPONENTS=OFF` for a Tilly-only build.

## Pipeline

1. The repository's Aurocks and ASDL Perl generators compile `Tilly.g` and
   `Tilly.asdl` into C. The parser constructs an arena-owned form tree. Each
   form retains its source byte offset, qualified name, argument text, raw
   payload and child forms. Both generators run at build time.
2. The executable embeds the checked-in Lua modules. CCAMR compiles their
   source together with the frontend's form data and executes the first pass.
   A normal build checks the bundled libraries against the Markdown example.
   The logical prefix `symbols.literals` maps to the `symbols/` directory.
   Add a new bundled module to both build manifests.
3. `check` resolves aliases in declaration order, decodes named arguments
   through the imported symbol packs, checks procedure bindings, and compiles
   each static PEG definition with Millstone. It does not open input documents.
4. `run` calls a named procedure once per file with fresh local bindings. The
   compiled PEG is reused across calls. Named helper rules carry capture
   boundaries through Millstone's recognizer. Semantic actions reconstruct
   values from successful postorder captures and construct a Millstone markup
   tree. The runner writes its HTML representation to standard output.
   Diagnostics go to standard error. Invalid programs and failed runs exit 1;
   invalid CLI usage exits 2.

## First-pass language

The public examples are the supported language fixtures. Procedures take one
String path and return a markup Document. They support local bindings, UTF-8
file reads (bytes are preserved), static grammar definitions, full-input
parsing, a failure guard with Raise, and Return. The markup library implements
the constructors used by the Markdown example. The example is a small
Markdown dialect.

PEG operations include ordered choice, sequence, reference, bounded or
unbounded repetition, negative lookahead, byte literals, captures, until, any
byte and end of input. Regex supports sequences of byte classes and escaped
CR/LF/TAB with optional `?`, `+`, or `*` suffixes. Bounds are limited to 256.
Markup actions can use a bound value or a heading level computed with
`Length(binding)`. Leaf payloads currently exclude literal braces. The string
pack accepts double-quoted strings without embedded quotes. Source comments
begin with `--` or `# ` outside raw payloads.

The first pass uses bundled imports, fixed procedure statement shapes and
the documented constructors. General user-defined libraries, inheritance,
arbitrary procedure expressions, and independently persisted CCAMR bytecode
are future extensions. Host file access is for trusted local programs.

## Expressions and systems programming

The prelude provides `G`, `Expr` and `SExpr`. Run top-level forms with
`build/tilly run PROGRAM`. Each top-level value is printed in source order.
When a procedure is selected, it runs after the top-level forms. Procedures
can return `String`, `Number` or `Boolean` with a bound value or a nested
expression, and keep the existing markup-document return path.

```text
Expr:Eval{1 + 2 * 3};
Expr:Eval(notation: polish){+ 2 1};
SExpr:Parse{(hello (from tilly))};
SExpr:Eval{(+ 2 (* 3 4))};
G:SystemCall{getpid};
G:Exec{printf '%s\n' 'one argument'};
G:System{printf '%s\n' hello | wc -l};
```

`Expr:Eval` supports decimal numbers, parentheses and arithmetic with
`+`, `-`, `*`, `/` and `%`. Infix supports unary signs. Polish uses
binary operators and accepts signed numeric literals. `SExpr:Parse` and
`SExpr:Render` parse a single form and return its canonical text through
Millstone. `SExpr:Eval` evaluates arithmetic S-expressions in Polish notation.

| Form or library | Behavior |
|---|---|
| `G:SystemCall` | Dispatch by name to `getpid`, `getppid`, `getuid`, `open`, `read`, `write` or `close`. For example, `G:SystemCall(name: write, fd: 1){hello}`. |
| `G:Exec` | Spawn a program found via PATH, inherit standard streams and wait. The payload is an argument list with single and double quotes and backslash escaping. |
| `G:System` | Run the payload through the host's shell and wait. |
| `G:LoadLib(name: Lib){./example.so}` | Load a native shared library with local symbol visibility. The optional name binds its numeric handle in the current scope. |
| `std.system.process` | `Pid`, `ParentPid`, `Uid`, `Exec` and `System`. |
| `std.system.fd` | `Open{path}` opens read-only, `Read(fd: fd, count: 32)` returns bytes, `Write(fd: 1){text}` returns the number of bytes written, and `Close(fd: fd)` closes a descriptor owned by Tilly. |
| `std.system.env` | `Get{NAME}` reads the environment and accepts an optional `default` string. |
| `std.system.dynamic` | `HasSymbol(library: Lib){symbol}` checks a loaded library for a symbol. |

The POSIX forms run only under `run`. `check` validates the program and
its static expressions without spawning commands, opening their input files,
or loading native libraries. Process forms return the child's exit status as an
integer (128 plus the signal number for signal termination). The Tilly CLI
itself reports success when evaluation completes. Native calls surface host
errors as diagnostics. Descriptor reads and writes are single operations and
may be short. Shared library support covers loading and symbol lookup.
