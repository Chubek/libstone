# Defining Typus types from Lua

`typus.lua` is a standalone Lua source builder (Lua 5.3+); it has no native
dependencies and does not embed or invoke Typus. Add this directory to
`package.path`, then construct a book:

```lua
local typus = require("typus")
local book = typus.book("Demo")
book:primitive("Token")
    :alias("Text", "String")
    :newtype("UserId", "Int")
    :record("Entry", {{"key", "String"}, {"value", "A"}}, {{"A", "Type"}})
    :variant("Option", {{"None", {}}, {"Some", {"A"}}}, {{"A", "Type"}})
io.write(book:source())
```

Run `LUA_PATH='./lua/?.lua;;' lua demo.lua > demo.typ` from the typus directory,
then `./typus check demo.typ`. All methods return the book, except `source()`,
which returns the complete book as a string. `opaque(name, sort, parameters)`
and `primitive(name, sort, parameters)` default `sort` to `"Type"`.
`alias(name, expression, parameters)`, `record(name, fields, parameters)`, and
`variant(name, constructors, parameters)` accept an optional dense array of
`{name, type_expression}` parameters. Fields use the same pair format;
constructors are `{name, {argument_type_expression, ...}}`. `newtype(name,
expression)` has no parameters.

Expressions are **raw Typus syntax**, not escaped or parsed Lua values. Use only
trusted input: even a single line can contain extra Typus syntax. Identifier
and array shape checks catch simple mistakes but do not validate declarations.
The generated book must be checked by Typus; errors, namespace collisions, and
all semantic rules are the checker's responsibility. This builder covers the
type declarations above, not imports, definitions, proofs, record inheritance,
primitive attributes, or every feature of the Typus language. It does not sandbox
Lua scripts. Installation and CLI integration are not automatic.

From the typus directory, run `lua tests/test_lua.lua` for builder tests and
`python3 tests/test_lua_integration.py -v` to generate books and check them with
the local `typus` executable. The integration tests skip if Lua is unavailable.
