# Lua 5.4 profile

This Shiba30 process profile requires Python 3 and the dynamically loadable
`lua5.4`, `tree-sitter`, and `tree-sitter-lua` libraries. Tested with Lua 5.4.9,
Tree-sitter 0.26.9, and tree-sitter-lua 0.5.0. The grammar's ABI must be
supported by the Tree-sitter runtime. The Python standard library is sufficient;
the profile uses `ctypes` and does not require the Python Tree-sitter package.

From the repository root, with Shiba30's external parser support enabled:

```sh
shiba-front --profile lua --target ast --format json cornerstone/Shiba30/languages/lua/example.lua
```

Parsing validates the chunk with Lua's reference `luaL_loadbufferx` before
building the tree. The opt-in checker uses the same text-only loader and
discards the compiled chunk. `CHECKED` means that the Lua 5.4 compiler accepted
the source, including its constraints on `goto`, `break`, local attributes,
and varargs. The loader never executes the chunk or opens Lua standard
libraries. Dynamic types, global names, and runtime behavior are not checked.

```sh
shiba-front --profile lua --analyze --require-checked cornerstone/Shiba30/languages/lua/example.lua
cornerstone/Shiba30/languages/lua/checker.py < cornerstone/Shiba30/languages/lua/example.lua
```

The standalone checker only requires Python and `lua5.4`; it does not load
Tree-sitter.

The AST slot contains a structural syntax tree: the Tree-sitter grammar's
named nodes, with punctuation, keywords and operators as `token` nodes.
Comments are retained; inter-token whitespace is implicit in the byte ranges.
Shiba30 also exposes this tree as the CST. The `chunk` root spans the complete
input, and child ranges are half-open offsets into the original bytes. An
initial UTF-8 BOM and initial `#` line are ignored as Lua file headers. Lua
source spellings are preserved in leaf text and string content; bytes that
cannot appear in Shiba's UTF-8 node text are rendered as `\xNN`.

Lua diagnostics usually identify a line rather than a column, so their byte
offset refers to the line start, or to the end of input for an unexpected EOF.
If the grammar cannot represent a chunk accepted by Lua, the profile reports
that mismatch without publishing a recovery tree. Shiba30's process provider
applies its input, output, timeout, and tree limits, and rejects raw NUL input.

Run the standalone wire-protocol tests with
`python3 cornerstone/Shiba30/languages/lua/test_parser.py`.
