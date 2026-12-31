# MuLL language and embedding reference

MuLL is a dynamically typed, lexically scoped language in Firestone's
`LibDSL.hpp`. It validates source, reduces a term graph with LibDSL, and can
interpret the result or compile it to Linux x86-64 native code. Embedding the
core requires only the public header and C++20.

## Layout

| Directory | Responsibility |
| --- | --- |
| `../rwbank/` | S-expression graph rewrites and native instruction-selection patterns |
| `stdlib/` | Discoverable MuLL packages and aggregate installer facades |
| `native/` | C++ implementations of the five base packages and Firestone authoring helpers |
| `bin/MuLL` | Bash launcher |
| `cli/` | Command driver, C++ worker, `mull(1)` and `mull(5)` |
| `mu3ac/` | Three-address lowering, x86-64 native backend and runtime |

Keep `stdlib/` and `native/` alongside `LibDSL.hpp` under `mull/` if you
embed the native base packages.

## C interoperability

The [C99 API](capi/README.md) lets a C host run MuLL, exchange values,
call script closures and expose C callbacks through records such as
`C:Scale(12)`. Build the `mull_c` shared library and include `mull.h`.
The [native linker interface](cli/README.md#packages-versus-native-libraries)
also supports direct calls to linked numeric C functions from x86-64 programs.

## Embed

```cpp
#include "LibDSL.hpp"
#include "mull/stdlib/Stdlib.hpp"

mull::Runtime vm({"/absolute/path/to/mull/stdlib"});
mull::stdlib::install(vm);
vm.stdoutSink = [](std::string_view text) { std::cout << text; };
auto result = vm.run("return 6 * 7;", "example.mull");
assert(result.number() == 42);
```

Runtime methods:

| Method | Meaning |
| --- | --- |
| `run(source, name = "<input>")` | Parse, validate, reduce the graph, and evaluate. |
| `parse(source, name = "<input>")` | Return the unoptimized tree without evaluation. |
| `compile(source, name = "<input>")` | Return the validated and optionally reduced program as an S-expression. |
| `runFile(path)` | Bounded file read followed by `run`. |
| `define(name, value, mutableBinding = false)` | Add a host global; duplicate names throw. |
| `get(name)` | Retrieve the current value of a global binding. |
| `registerLibrary(name, value)` | Register a native package implementation. |
| `addLibraryPath(path)` | Append a discovery root. |
| `loadLibrary(name)` | Import a package; return nil on failure. |
| `lastError()` | Last import diagnostic; successful imports clear it. |

The constructor takes an ordered root list. By default it tries `mull/stdlib`
relative to the working directory, then next to the header.
Pass an empty list to start without discovery roots. Installed package files
are normally under `<prefix>/share/firestone/mull/stdlib`; pass that path explicitly.

Use `mull::Value` for host values. `Value::Native` is
`std::function<Value(const Value::List&)>`; `mull::arity` validates argument
counts. Accessors include `number`, `string`, `list`, `object`, `member`,
`call`, `text`, `type`, and `truth`. A default value is nil.

C++ script callables borrow their runtime: keep it alive until their last call.
Runtime objects cannot be copied or moved.
Each instance is single-threaded; independent instances have independent state.
Reentering `run` from a native callback throws. Native callbacks can invoke a
function argument with `Value.call` instead.

## Tilly and Extens1bl interoperability

MuLL is an Extens1bl execution backend (`EX1_MULL`) and can use its native
registry through `extens1bl(name, ...)`. See
[Extens1bl](../../../tourchstone/extens1bl/README.md) for registry signatures,
integer precision checks, and structured lists and records.

The reverse integration is optional. Build/install Extens1bl with
`EXTENS1BL_WITH_TILLY=ON`, then configure MuLL with `-DMULL_WITH_TILLY=ON`
and `CMAKE_PREFIX_PATH` pointing to that installation. In interpreted MuLL
(including the C API), `Tilly:Available()` reports whether Tilly exists and
`Tilly:Eval(source, result_schema)` evaluates a complete Tilly Program using
the actual typed SDK. For example:

```mull
val script <- "G:Declare(Program, type: CLI, specs: YAML){\n $schema: \"CLISpecs.schema.json@v1\"\n name: \"Example\"\n}; Expr:Eval{6*7};";
return Tilly:Eval(script, "i64");
```

For C++ embedders, include `mull/native/tilly/Native.hpp` and call
`mull::tilly::install(vm, registry)`; the optional registry is snapshotted
by Extens1bl, and lets Tilly scripts invoke host functions as `Host:Call`.
The result schema is mandatory, including for scalars. Values are copied
into MuLL; i64 results must fit binary64 exactly. This integration is not
available in the Mu3AC native backend. Execute trusted source only.

## Syntax

```mull
val constant <- 10;
var count <- 0;
ref alias <- count;
alias <- alias + 1;
val square <- fn(x) { return x*x; };
if count < constant { count <- square(count); }
else { count <- 0; }
while count < 5 { count <- count + 1; }
```

`val` is immutable; `var` is mutable; `ref` aliases an existing mutable cell.
References require an identifier initializer. Parameters are mutable local
bindings initialized by value; sharing mutation uses captures, not ref parameters.
`<-` also assigns to an existing mutable name. Assignment is a statement.
Braces introduce scopes; same-scope duplicate declarations are errors.

Statements require semicolons except blocks, `if`, and `while`.
Conditions may be parenthesized. `else if` is supported. `break;` exits a loop
but cannot cross a function boundary. `return expression;` returns immediately;
`return;` returns nil. At top level, return ends the run or package. Otherwise
the last statement value is the result; an empty program/block returns nil.
Top-level bindings persist across runs. Closures retain live lexical environments,
including subsequent assignments/declarations. Recursion is supported, without
tail-call elimination.

Identifiers are case-sensitive ASCII `[A-Za-z_][A-Za-z_0-9]*`. Keywords are
`val var ref fn if else while return break and or not true false nil`.
Comments start with `#` or `//` and extend to the newline. Strings can contain
arbitrary bytes; whitespace outside strings is space, tab, CR, or LF.

### Values

- `nil`, Booleans, finite binary64 numbers, byte strings, lists, records, and functions.
- Only **nil and false** are falsey. Zero and empty collections are true.
- Decimal numbers accept a fractional part and exponent. Overflow and nonzero
  literals rounding to zero are errors; arithmetic underflow follows binary64.
- Strings: `"text"`, with `\n \r \t \0 \\ \"` escapes. Indexing and length
  are byte-based. Unknown escapes are errors.
- `$E?` inside a string literal expands once to the last import error when
  evaluated. Other interpolation is supplied by `printf:Format`.
- Lists: `[1, "two", [3]]`; `xs[0]` retrieves an element.
- Records: `{name: "MuLL", "other-key": 1}`; `r:name` or `r["name"]`.
- Collections are structurally immutable; library updates return new values.
  Indexes must be nonnegative integral numbers in range. Missing keys throw.
- Equality is structural, with different kinds unequal and functions compared
  by identity. There is no implicit numeric/string coercion.
- `object:Method(args)` selects a member then calls it, **without** an implicit
  receiver argument. Methods capture state when needed.

### Operators (lowest precedence first)

| Operators | Meaning |
| --- | --- |
| `or` | Return left if true, otherwise evaluate and return right. |
| `and` | Return left if false, otherwise evaluate and return right. |
| `== !=` | Equality and inequality. |
| `< > <= >=` | Numeric ordering. |
| `+ -` | Numeric arithmetic; `+` also concatenates two strings or two lists. |
| `* / %` | Numeric multiplication, division, remainder (`fmod`). |
| unary `+ - ! not` | Numeric sign or Boolean negation. |
| `:name [index] (args)` | Member, index, and call postfixes. |

Binary operators associate left-to-right. Operands and arguments evaluate
left-to-right. `and`/`or` skip unused operands and do not catch exceptions.
Division/remainder by zero and nonfinite numeric results throw.

### Grammar outline

```ebnf
program     = { statement } ;
statement   = ("val" | "var" | "ref") name "<-" expression ";"
            | expression [ "<-" expression ] ";"
            | "return" [ expression ] ";"
            | "break" ";"
            | "if" expression block [ "else" (block | if-statement) ]
            | "while" expression block | block ;
block       = "{" { statement } "}" ;
primary     = number | string | name | "true" | "false" | "nil"
            | "(" expression ")"
            | "[" [ expression { "," expression } ] "]"
            | "{" [ key ":" expression { "," key ":" expression } ] "}"
            | "fn" "(" [ name { "," name } ] ")" block ;
key         = name | string ;
```

Expressions combine primaries with the precedence table above. Trailing commas
are not accepted. Parenthesize a bare record expression at statement start to
distinguish it from a block. Assignment/ref targets receive semantic checks.

## Firestone record `FS`

Use `FS:Module:Operation(...)` directly in the CLI or a runtime built with
`Firestone::native_dsl`. For example, `return FS:Memory:Align(13, 8);`
returns 16. The [Firestone reference](native/firestone/README.md) lists all
bindings and shows how to build, verify, rewrite and execute expressions.

## Host record `G`

`LoadLib(name)`, `Native(name)`, `GetStdout()`, `DieWith(value)`, `Assert(value)`,
`Str(value)`, `Type(value)`, and `Len(value)` are the core services.
`GetStdout()` returns a callable accepting one string, following the host's
current `stdoutSink`. `Len` counts string bytes/list elements/record entries.
`Str` produces display text, not a serialization format; numbers use 17
significant digits and record keys display in sorted order.

## Packages

Discovery searches `<root>/<name>/Package.mull` in root order. Names contain only
ASCII letters, digits, underscores, and hyphens. A package runs in an isolated
environment containing `G` and, when enabled, `FS`. It must return a record. It can define private
bindings and return closures. Successful results are cached per runtime/name;
failed imports can be retried, and recursive imports are detected. Once a file
is found, its failure is reported rather than falling through to another root.

The five native `Package.mull` facades return `G:Native("name")`. Their records
must first be registered by `mull::stdlib::install(vm)` or the
individual library installer. Registration compiles into the application;
there is no runtime compilation or dynamic shared-library ABI.

```mull
val Printf <- G:LoadLib("printf") or G:DieWith("Import Error: $E?");
Printf:SetMainSink(G:GetStdout());
Printf:Println("ready");
```

`LoadLib` converts discovery/parse/evaluation exceptions to nil and records their
message. Success clears that message, including cache hits. Other runtime errors
throw `mull::Error`, with source name, line, and byte column.
Syntax and static semantic errors occur before any effects. Runtime failures preserve earlier effects.

## Standard library

| Package | Members |
| --- | --- |
| `printf` | `SetMainSink(fn)`, `Format(template, ...)`, `Printf(template, ...)`, `Print(...)`, `Println(...)` |
| `terminal` | `Write(string)`, `Clear()`, `Color(code, string)` |
| `math` | `Abs(x)`, `Floor(x)`, `Ceil(x)`, `Sqrt(x)`, `Pow(x,y)`, `Min(x,y)`, `Max(x,y)`, `Pi` |
| `text` | `Split(text, sep)`, `Join(strings, sep)`, `Replace(text, from, to)`, `Upper(text)`, `Lower(text)` |
| `list` | `Range(start,end)`, `Map(xs,fn)`, `Filter(xs,fn)`, `Fold(xs,initial,fn)`, `Push(xs,value)`, `Set(xs,index,value)` |

- Formatting uses `{}` placeholders, `{{`/`}}` for literal braces, and exact
  argument counts. `Print`/`Println` concatenate without separators. Output
  functions return nil; `Format` returns a string. Sinks receive one string.
  Recursive writes through the same package sink raise an error; a sink can
  replace itself for subsequent writes.
- Terminal functions use the runtime stdout callback directly; `Color` returns
  an ANSI SGR-wrapped string for integral codes 0–107. `Clear` writes ANSI bytes.
- Text split preserves empty fields. Empty split separators/replacement search
  strings throw. Replace is nonoverlapping. Case conversion is ASCII-only.
- Range is integral, ascending, end-exclusive, within ±(2^53−1), with at most
  1,000,000 elements. Map/filter callbacks receive one element; fold callbacks
  receive accumulator then element. Processing is in list order.

## Limits and lifetime

The [expanded library catalogue](stdlib/README.md) documents the 30 additional
portable packages: option, result, function, predicate, pair, sequence, slice,
search, sort, set, stack, queue, deque, vector, matrix, statistics, integer, bit,
combinatorics, range, string, ascii, csv, path, url, semver, units, geometry,
color, and assert. All use the same loader and execution budgets.

Host-configurable defaults: `maxSteps=1000000`, `maxCallDepth=128`,
`maxFrames=100000`, `maxSourceBytes=4194304`. `run` resets steps; nested imports
and script callbacks share that budget. Frames count cumulatively for a runtime.
The environment arena is freed on runtime destruction. Parser nesting and
operator chains and collection nesting are limited to 256; evaluator nesting is limited to 512.
Limits count interpreter work, not native callback time or arbitrary host memory.

The language has no classes, catch syntax, or mutable collection elements.
The optional [Mu3AC backend](mu3ac/README.md) compiles analyzed entry programs to
Linux x86-64 native code; the interpreter remains the default. Extend services
using native packages and the same value API.

## Command line and installation

Run `firestone/libdsl/mull/bin/MuLL` from the repository root. The
[CLI reference](cli/README.md) covers build and installation, graph and native
artifacts, and third-party numeric C-ABI bindings. Installed manuals are
`mull(1)` and `mull(5)`.

## Graph reduction

MuLL serializes source nodes as `(op "text" (names ...) (site line column)
child ...)`. It checks duplicate bindings, reference/assignment targets, known
immutable writes, and loop boundaries before rewriting, including in unreachable
code. Captures and late-bound names are resolved at runtime.

LibDSL reduces a shared term graph outermost-first using directed
`(rewrite name pattern replacement)` forms from [`../rwbank/mull.sexpr`](../rwbank/mull.sexpr).
The defaults simplify literal short circuits, `not` on Boolean or nil literals,
and numeric unary plus. Reduction preserves operand effects and source sites
but can change the number of execution steps.

`runtime.rewrites.optimize` controls reduction and `runtime.rewrites.maxSteps`
bounds it (default 1,000 rewrites). `loadRules(source)` or `loadDirectory(path)`
transactionally replaces the rules. Directory loading considers sorted `.sexpr`
rewrite files; `mull-native.sexpr` supplies instruction tiles separately.
Custom rules are trusted and must preserve MuLL semantics and node shape. Keep
the snapshot in `LibDSL.hpp` synchronized with `mull.sexpr` for header-only
embeddings; the CLI reads the rule bank directly.
