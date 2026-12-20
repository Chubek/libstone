# Tria

A C11 parser combinator library with a small PEG-style grammar language and
a Python 3.10+ binding. The C engine has no external dependencies. This is
an independent API with its own grammar syntax.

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
    PYTHONPATH=. python3 examples/coordinates.py '(12,-7)'
    ./tria_embed_example

The C demo prints each named rule and the input span it matched. The settings
grammar shows explicit whitespace and comma separators. The Python example
returns signed coordinates from a dataclass. The embedding example reads a
non-terminated buffer and visits its captures after freeing the grammar.
With a CMake build, use `./build/demo`, `PYTHONPATH=build/lib`, and
`./build/tria_embed_example` in these commands.

## Install the C SDK

    cmake -S . -B build
    cmake --build build
    cmake --install build --prefix "$HOME/.local"

The SDK installs `tria.h`, `tria_embed.h`, the static and shared libraries,
and a CMake package. In a separate CMake project:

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

Rules use ASCII identifiers and end in a semicolon. Forward references
and recursive calls after consuming input are supported. Whitespace and
# through end of line are ignored between grammar tokens. Input whitespace
is explicit. Add a rule such as ws = [ \\t\\n\\r]*; where needed.

| Syntax | Meaning |
|---|---|
| 'hello' or "hello" | Exact bytes, including spaces |
| [a-zA-Z_] or [^0-9] | One byte in a class or its complement |
| . | Any single byte |
| (a b) | Group a sequence |
| a &#124; b | Ordered choice, first successful branch wins |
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
At tied failures only one expectation is reported.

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
