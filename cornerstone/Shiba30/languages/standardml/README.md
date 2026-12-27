# Standard ML

The `standardml` profile parses a single UTF-8 Standard ML '97 source file
without preprocessing. It covers the core and module syntax, including
patterns, datatypes, exception handlers, fixity declarations, structures,
signatures, sharing, and functors. The AST projects the named grammar rules.
The CST also keeps punctuation, keywords and nested block comments; whitespace
can be recovered from the original source between ranges. Both trees use
half-open byte offsets into the input.

```sh
shiba-front --profile standardml --target cst cornerstone/Shiba30/languages/standardml/example.sml
shiba-front --profile standardml --require-checked cornerstone/Shiba30/languages/standardml/example.sml
```

## Runtime and coverage

- **Syntax:** POSIX shell and a Tree-sitter runtime with grammar ABI 15
  support (0.25 or 0.26; verified against 0.26.9 on Linux). The launcher uses
  the executable `parser-native` installed next to it when CMake finds the
  Tree-sitter development package. Otherwise it builds the shipped parser
  sources in a private temporary directory using that development library
  and a C11 compiler (`CC`, default `cc`).
  Node and the Tree-sitter CLI are needed only to regenerate the vendored
  grammar; parsing needs no network access.
- **Static checking:** Python 3.8+ and MLton with its Basis Library on `PATH`
  (verified with MLton 20241230). Checking is off by default; use `--analyze`
  or `--require-checked`. The checker invokes `mlton -stop tc source.sml` in a
  private directory, stopping after parsing and elaboration. It never
  executes the input, generates an executable, or loads a user-supplied MLB
  project. Compiler warnings do not prevent a `CHECKED` result. A missing
  compiler or an unusable compiler result leaves the check `INCOMPLETE`.
- **Grammar limits:** The syntax tree retains infix declarations and the
  surface sequence of operands/operators. Scoped fixity resolution,
  constructor status, overloading, string alphabet ranges, and module
  matching are decided by the checker. The syntax grammar uses portable text
  constants (ASCII source characters and Standard ML escapes); UTF-8
  comments are supported. Implementation-specific constructs such as
  SML/NJ `where Structure = Other` equations, CM/MLB directives, or MLton
  FFI declarations are outside this profile. Checking assumes one
  standalone source unit and the compiler's installed Basis Library.
- **Diagnostics:** Syntax recovery nodes become syntax errors, with no
  recovered tree published. A generic syntax error points to the start of
  the erroneous region; a missing token is reported at its insertion point
  when the parser identifies one. The checker returns the first located
  compiler error, with MLton line and byte column converted to an input
  byte offset. MLton-specific line directives can prevent location mapping.

## Native deployment

Build once with the following command from this profile's directory. Keep
`parser-native` executable and next to `parser.sh` in the trusted profile
directory; deployment then needs only the matching Tree-sitter runtime.

```sh
"${CC:-cc}" -std=c11 -O2 -Igrammar/src tree.c \
  grammar/src/parser.c grammar/src/scanner.c -ltree-sitter -o parser-native
```

The source fallback needs `tree.c`, `grammar/src/parser.c`,
`grammar/src/scanner.c`, and `grammar/src/tree_sitter/parser.h` in the same
relative layout. Both paths give source input only to Tree-sitter.

## Sources and verification

The MIT-licensed grammar and comment scanner are from
[Matthew Fluet's tree-sitter-sml](https://github.com/MatthewFluet/tree-sitter-sml/tree/fd4b4955bb998262840ab8119885b3edf20ea75a),
with extensions disabled, corrected typed and layered patterns, explicit
unterminated-comment diagnostics, and lexical rules checked against
[The Definition of Standard ML (Revised)](https://github.com/SMLFamily/sml97),
§2.2. The examples use pervasive types and qualified Basis structures
documented in `.aux/sources-of-truth/sml-basis/`.

To update the generated `grammar/src/parser.c` and
`grammar/src/tree_sitter/parser.h`, run `tree-sitter generate --abi 15` from
`grammar/` with Tree-sitter CLI 0.26.9. The generated `grammar.json`,
`node-types.json`, `alloc.h`, and `array.h` are not needed by this profile.

Run the profile's direct wire tests with
`python3 cornerstone/Shiba30/languages/standardml/tests/test_profile.py`.
Typechecking tests are skipped if MLton is absent.
