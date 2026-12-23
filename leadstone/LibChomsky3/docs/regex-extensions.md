# Named regex extensions

Define a regex fragment once and reuse it in larger patterns. libchomsky3
exposes a C API usable from C++; RegexPPC exposes the same definition and
expansion model through its embedded Lua `define(name, regex)` function.

## C and C++

Include `<chomsky3/regex_extensions.h>` and link `chomsky3`. Create a registry
with `chomsky3_regex_extensions_new()`, add fragments with
`chomsky3_regex_extensions_define()`, then pass the registry and a pattern to
`chomsky3_regex_extensions_compile()`. For example:

```cpp
chomsky3_regex_extensions_define(extensions, "digit", "[0-9]");
chomsky3_regex_extensions_define(extensions, "pair", "{digit}{2}");
// Compile "^{pair}-{pair}$" with chomsky3_regex_extensions_compile().
```

In this API, fragments and patterns use Chomsky3's byte-oriented ERE dialect.
`{name}` references an extension. Names are case-sensitive ASCII identifiers
(`A`–`Z`, `a`–`z` or `_`, followed by zero or more of those characters or digits).
References can point to definitions added later. Inside a bracket class, or
when the opening brace is escaped (`\{name\}`), the text is literal. Numeric
quantifiers such as `{2,4}` still work.

Each reference expands into a noncapturing group, so an alternation stays
together and a quantifier applies to the whole fragment. Explicit capturing
groups inside a fragment still count at every occurrence. Numeric
backreferences are interpreted using the complete expanded pattern's group
numbers. Prefer `(?:...)` inside reusable fragments unless their captures are
intentional.

`chomsky3_regex_extensions_define_builder()` copies the ERE from a complete,
nonempty regex builder. `chomsky3_regex_extensions_expand()` returns expanded
text for callers that want to inspect or pass it to another Chomsky3 entry
point; release it with `chomsky3_regex_extensions_free_pattern()`.

The registry owns copies of its definitions. Registries are independent of
one another and of compile contexts; synchronize edits and destruction with
other access to a registry. Once compilation returns, the pattern can outlive
the registry. An explicit compile context must still outlive its patterns.
Context compile validators run on the expanded ERE. Ordinary
`chomsky3_compile()` and `chomsky3_regex_builder_compile()` do not perform
expansion themselves.

The API reports a `chomsky3_error_t`. Registration rejects invalid arguments,
empty fragments and duplicate names. Expansion reports malformed references,
undefined names, cycles, unbalanced groups or classes, and trailing escapes.
It limits nesting to 64 references and output to 8 KiB, and rejects names or
fragments larger than 8 KiB when registered. Reference and ERE errors in
unused definitions may go undetected; the ordinary compiler validates the
expanded ERE. Compilation propagates compiler and plugin errors.

Build and run the [complete C++ example](../examples/regex-extensions.cpp):

```sh
cmake -S . -B build -DCHOMSKY3_BUILD_EXAMPLES=ON
cmake --build build --target regex-extensions
build/bin/examples/regex-extensions 2026-12-20
```

## Lua in RegexPPC

Place a Lua block in the declaration section of a Flex-style input and use
the registered name in rules or other definitions:

```text
%lua {
    define("pair", "{digit}{2}");
    define("digit", "[0-9]");
}
%%
{pair} { printf("PAIR %s\n", yytext); }
```

In a re2c-style `/*!regexppc ... */` block, write
`regexppc:lua { define("pair", "digit{2}"); }` and use the bare identifier
`pair` in rules and other definitions. `define` takes strings containing the
**scanner's regex syntax**, rather than Lua patterns. The scanner still
handles its usual quoted regex literals and lexer restrictions (for example,
no backreferences). The embedded QaMRpp Lua interpreter passes backslashes
through in quoted strings: write `define("digit", "\d")` for the ERE digit
class.

A Flex input or a single re2c-style block gets its own registry. Lua and
native scanner declarations share it, and duplicate names are errors across
both. Each `define` call must pass exactly two strings. Invalid declarations
or rule expansions cause `regexppc` to print a diagnostic and exit nonzero.
The generated scanner does not need Lua.

Generate and run the [Lua example](../examples/regex-extensions.l):

```sh
cmake -S . -B build
cmake --build build --target regexppc
build/regexppc/regexppc --flex examples/regex-extensions.l -o build/date-scanner.c
cc build/date-scanner.c -o build/date-scanner
echo 'on 2026-12-20' | build/date-scanner
```
