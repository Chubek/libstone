# Python profile

`profile.yaml` uses the parser and compiler shipped with CPython 3.12 or later
(`python3` on `PATH`; tested with 3.14.10). The syntax for a Python module
and its AST node classes follow the installed CPython release. The profile
requires Shiba30's external-process provider and permission to launch its two
executables.

The parser defaults to UTF-8, accepts an optional UTF-8 BOM, and honors PEP 263
source-encoding cookies, including Latin-1, Windows-1252, Shift JIS, and
GB18030. The parser accepts LF, CRLF and CR and reports half-open ranges in the
original prepared bytes. Node text is always UTF-8. A diagnostic without a
usable CPython location falls back to byte zero.

Non-UTF-8 input must decode incrementally with an unambiguous original byte
boundary for every character, and its physical newline bytes must decode
unchanged. The profile rejects inputs that require decoder state changes (such
as ISO-2022-JP shift sequences), emit multiple characters together, or alter
physical line breaks. A UTF-8 BOM and an incompatible cookie are rejected.

`parser.py` uses `ast.parse` in module (`exec`) mode. Its tree uses CPython AST
class names and child order (`ast.iter_child_nodes`); a shared CPython operator
or context object gets a separate wire node at each occurrence. A node's text
holds its original literal spelling decoded to UTF-8 for `Constant` nodes, or
JSON containing any string, integer and nonempty string-list fields on other
nodes. The `Module` covers the entire input. Ranges are widened to contain children
where needed (for instance, decorators); a node without its own CPython
location uses its children's ranges or a zero-width enclosing anchor.
The output does not retain child field names, trivia or optional `# type:`
comments. There is no separate token-preserving CST.

The enabled `checker.py` compiles the AST and discards the code object. This
includes CPython's compile-time scope and context checks, such as illegal
`nonlocal`, duplicate parameters and `break` outside a loop. It does not
execute the module, load its imports, run type checking, resolve external
names or report compiler warnings. Both stages remain subject to CPython and
Shiba30's process resource limits.

From this directory, run the example through Shiba30 with:

```sh
shiba-front --profile python --target ast --require-checked examples/patterns.py
```

Run the providers and standalone tests directly with:

```sh
./parser.py < examples/patterns.py
./checker.py < examples/patterns.py
python3 tests/test_protocol.py
```
