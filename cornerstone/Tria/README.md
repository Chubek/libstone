# Tria

A C11 parser combinator library with a PEG-style grammar language, a C SDK
for reducing captures and defining grammar dialects, and bindings for Python
3.10+, Lua, and CCAMR. The C engine has no external dependencies.

## Build on Linux

    make
    make check

Use `tria.h` with `libtria.a`, or copy `tria.c`, `tria.h`, and `tria_embed.h`
into your project.
The Python binding, tests, and coordinate example need Python 3.10+.
The binding loads libtria.so from the module's own directory.

For an out-of-tree CMake build:

    cmake -S . -B build
    cmake --build build
    ctest --test-dir build --output-on-failure

With CMake, the Python module and its shared library are in `build/lib/`
(or the configuration subdirectory for multi-config generators). CTest runs
the Python checks when a Python 3.10+ interpreter is available.

## Examples

From the Tria directory after `make`:

    ./demo '12+(3+45)'
    ./demo '12+(3+45)' examples/sum.tria
    ./demo 'port=8080, mode=dev' examples/settings.tria
    ./demo '1h30m15s' examples/duration.tria
    PYTHONPATH=. python3 examples/coordinates.py '(12,-7)'
    ./tria_embed_example
    ./tria_evaluate_example '7+(12+3)'
    ./tria_meta_example

The C demo prints each named rule and the input span it matched. The settings
grammar shows explicit whitespace and comma separators. The Python example
returns signed coordinates from a dataclass. The embedding example reads a
non-terminated buffer and visits its captures after freeing the grammar.
With a CMake build, use `./build/demo`, `PYTHONPATH=build/lib`, and
prefix the `tria_*_example` executables with `./build/`.

- [`duration.tria`](examples/duration.tria) parses ordered time units with
  PEG choice and lookahead. Try `1h30x` to see the tied expectations.
- [`evaluate.c`](examples/evaluate.c) reduces captures to an integer and
  reports overflow at the offending capture. The sample expression prints `22`.
- [`metagrammar.c`](examples/metagrammar.c) uses one lowering callback with two
  different grammar notations to generate equivalent Tria grammars.

## Install the C SDK

    cmake -S . -B build
    cmake --build build
    cmake --install build --prefix "$HOME/.local"

The SDK installs `tria.h`, `tria_embed.h`, `tria_sdk.h`, `tria_meta.h`, the
static and shared libraries, and a CMake package. In a separate CMake project:

```cmake
find_package(Tria CONFIG REQUIRED)
add_executable(my_app main.c)
target_link_libraries(my_app PRIVATE Tria::tria)
```

Use `Tria::tria_shared` to link dynamically. If CMake does not find the SDK,
configure the consumer with `-DCMAKE_PREFIX_PATH="$HOME/.local"` or the
prefix you installed into.

## Inline and file modes

    tr_error e;
    tr_grammar *g = tr_compile(
        "sum = atom ('+' atom)* ;"
        "atom = number | '(' sum ')' ;"
        "number = [0-9]+ ;", &e);

For a standalone grammar use tr_file("examples/sum.tria", &e) instead.
Both functions return NULL on failure. See `examples/demo.c` for a complete driver.
The grammar source can be discarded after compilation.

Rules use ASCII identifiers and end in a semicolon. Use `=` or `<-` between
a rule name and its expression. Forward references
and recursive calls after consuming input are supported. Whitespace and
# through end of line are ignored between grammar tokens. Input whitespace
is explicit. Add a rule such as ws = [ \\t\\n\\r]*; where needed.

| Syntax | Meaning |
|---|---|
| 'hello' or "hello" | Exact bytes, including spaces |
| [a-zA-Z_] or [^0-9] | One byte in a class or its complement |
| . | Any single byte |
| (a b) | Group a sequence |
| a &#124; b or a / b | Ordered choice, first successful branch wins |
| a? / a* / a+ | Optional, zero or more, one or more |
| &a / !a | Positive or negative lookahead, no captures |

Use backslash escapes for newline (\n), tab (\t), carriage return (\r)
and literal punctuation. In C strings double each backslash. Suffixes bind
before lookahead, then sequence, then choice. Repetition is greedy and
does not give input back. Put longer overlapping alternatives first.
An empty quoted string matches zero bytes.

## Type mode

    from dataclasses import dataclass
    from typing import Literal
    from tria import Parser

    @dataclass
    class Assignment:
        name: str
        operator: Literal["="]
        value: int | str

    parse_assignment = Parser(Assignment)
    assert parse_assignment.parse("x=-7") == Assignment("x", "=", -7)

The binding builds expressions through the C ABI. Each dataclass becomes a
named sequence of its init fields in declaration order. Use trusted Python
models with resolvable annotations. Field defaults do not make fields optional.

- str matches an ASCII identifier. int matches signed decimal with optional minus.
- Literal accepts one or more exact strings. Punctuation is retained.
- A union tries alternatives in annotation order. Put None last for optional fields.
- list[T] matches zero or more adjacent T values. For separators, put a
  separator and the next item together in a nested dataclass (see test.py).
- Recursive dataclasses work when recursion advances the cursor.
- Unsupported annotations raise TypeError. Parse failures raise ValueError.

## Embedding with owned results

Include `tria_embed.h` to parse a host buffer without requiring it to be
NUL-terminated. Compile a grammar with `tr_compile` or `tr_file`, then call:

```c
tr_document *doc = tr_document_parse(g, NULL, bytes, byte_count, &error);
```

Pass a rule name instead of `NULL` to select a different start rule. On
success, the document owns the input, the capture tree, and its rule names;
it can outlive the grammar and the caller's buffer. Use `tr_document_tree`
and `tr_document_input` to borrow read-only views. Release both together with
`tr_document_free`.
On failure, the function returns `NULL` and fills the optional diagnostic.
An embedded NUL is rejected at its byte offset, and a `NULL` buffer is valid
only with a byte count of zero. See [`examples/embed.c`](examples/embed.c)
for a complete program.

## Turning captures into values

Include `tria_sdk.h` and call `tr_document_fold` on a successful parse to
build an AST, evaluate an expression, or validate captured fields. A reducer
receives the matched bytes and the values of the rule's direct children in
source order. For example, a `number` reducer can convert its bytes to an
integer and a `sum` reducer can combine the child integers. Reducers run
after parsing, so losing alternatives and lookahead never invoke them.

The fold takes an optional release callback to clean up intermediate values,
including on failure. The caller owns the final value. A reducer can reject
a capture with a diagnostic located at that capture's first byte. See
[`examples/evaluate.c`](examples/evaluate.c) for a complete reducer and cleanup example.

## MetaGrammarSDK

`tria_meta.h` lets you define the syntax that describes a grammar. Build a
dialect with `tr_compile` or the C combinators, then call
`tr_meta_compile_with(dialect, start, lower, context, source, length, &error)`.
The dialect parses the supplied grammar source, and your `lower` callback
turns the resulting captures into rules using `tr_lit`, `tr_seq`, `tr_rule`,
and the other C builders. For example, a dialect can recognize
`name := value` and lower it to a rule named `name` that matches `value`.
Select another dialect at runtime to accept different grammar notation.

The SDK validates and finalizes the lowered grammar. The result can outlive
both the dialect and the grammar source. Syntax errors and lowering failures
report locations in the grammar source. Use `tr_meta_compile` for the
provided Tria dialect, or see [`examples/metagrammar.c`](examples/metagrammar.c)
for two custom dialects.

## Lua 5.3 and 5.4

CMake builds the module when the Lua development files are available. Choose
the interpreter that matches the version CMake linked:

```sh
LUA_CPATH='build/lua/?.so;;' lua5.4 examples/lua_coordinates.lua '(12,-7)'
```

```lua
local tria = require("tria")
local grammar = assert(tria.compile("number <- [0-9]+;"))
local captures, err = grammar:parse("42")
if captures then
    print(captures[1].text)
else
    print(err.line, err.column, err.message)
end
```

`grammar:parse(input[, start])` returns a preorder array with `name`, `text`,
zero-based half-open `begin` and `end` byte offsets, and a one-based `next`
index past the subtree. Failures return `nil` and a diagnostic table
(`offset`, `line`, `column`, `message`). Lua keywords such as `end` must be
indexed with brackets: `capture["end"]`.

## CCAMR

Build the native module with `-DTRIA_BUILD_CCAMR=ON`. CMake uses the CCAMR
headers in the repository by default; set `TRIA_CCAMR_INCLUDE_DIR` to use the
headers matching a separately built host. The module needs a compatible C++
ABI. From this directory:

```sh
cmake -S ../../headstone/CCAMR -B build-ccamr -DCCAMR_BUILD_CLI=ON -DBUILD_TESTING=OFF
cmake --build build-ccamr --target ccamr_cli
cmake -S . -B build -DTRIA_BUILD_CCAMR=ON
cmake --build build --target tria_ccamr
build-ccamr/ccamr_cli --lib-path build/ccamr examples/ccamr.lua
```

`meta.load_library("tria").parse(grammar, input[, start])` returns the rule
names and capture spans or raises a CCAMR error with the diagnostic. Like the
Lua module, `next` is a one-based subtree boundary and byte spans are
zero-based and half-open. Recover matched text with
`string.sub(input, capture.begin + 1, capture["end"])`. The two modules are
built in separate directories for their respective hosts.

## Building grammars and parsing directly

tr_new creates a builder. Combine expressions using the functions in
tria.h, register each named body with tr_rule, then call tr_finish.
tr_ref accepts a forward name. The builder copies text and owns all
expressions, including intermediate nodes. Builder errors persist until
reported by tr_finish. See check_sum and main in test.c.

A finished grammar can be shared across concurrent calls with separate
outputs. tr_parse takes a start name (NULL for the first rule), a NUL-terminated
input string, an unused tr_tree and an optional tr_error. It returns 1 for
full consumption. On failure it returns 0 and leaves an empty tree.
Diagnostics give a zero-based byte offset and one-based line and byte column.
The error lists distinct expectations at the furthest failure, up to the
diagnostic's size limit.

Each named rule produces a node in preorder. Its half-open byte span
[begin,end) refers to the original input. For node i visit direct children
with the following loop.

    for (size_t j=i+1; j<t.nodes[i].next; j=t.nodes[j].next) {
        /* inspect t.nodes[j] */
    }

Keep the input to read matched text. Call tr_drop(&t) before reusing a
successful output, then tr_free(g) after all trees are released.

## Limits

The engine matches bytes, including UTF-8 literal sequences. Classes and
dot operate on individual bytes. Embedded NUL is unsupported. Left recursion
and empty iterations are errors when reached. Grammar nesting is limited
to 128, expression call depth to 512 and each parse to ten million match
calls. Large sequences also contribute to depth. The engine backtracks
without memoization. Factor common prefixes to reduce repeated work.
