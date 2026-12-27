# Typed AST plugin

ASDL's native runtime already enforces structural schema types. The optional
`std.typed_ast` plugin layers an explicit **language semantic type model** over
that structural tree. A model declares named type constructors and their arities
and supplies one synthesis rule per ASDL type/constructor (products use
`@product`). A model can close over earlier binding analysis, a constraint
solution, or data from other ASDL tools; the checker itself is bottom-up and
does not invent language semantics or global type inference.

```lua
local T = asdl.lib.require("std.typed_ast")
local M = T.Model {
    types = { integer = 0, pair = 2 },
    rules = { expr = {
        Number = function(_, c) return c.type("integer") end,
        Pair = function(n, c)
            return c.type("pair", c.type_of(asdl.get(n,"first")),
                         c.type_of(asdl.get(n,"second")))
        end
    }}
}
local a = asdl.make("expr", "Number", {value=42})
local checked = M:check(a)
assert(T.Spelling(checked:root_type()) == "integer")
```

All reachable nodes must have a type supplied by an applicable rule. Types
are model-local interned constructor applications; cross-model types and
wrong arities fail closed. `M:check` freezes the structural graph and yields
read-only typed facts (use `type_of(node)`, `root()`, `root_type()`, or
`entries()`). The facts are tied to the checked graph, not mutable node
annotations. Use `asdl.make` / `asdl.map_children` / `asdl.clone` to construct a
replacement instead of mutating the checked input.

`T.Transform(checked, fn)` accepts a trusted pass using actual ASDL transformation
tools; it checks the replacement tree and requires the same structural *and*
semantic root type. `T.Rewrite(checked, rule, order?)` delegates to
`std.rewrite.Rewrite` with a `std.sourcemap` and returns a checked replacement
and provenance map. New nodes must receive new rule-based facts. This proves
only the declared type checks, not preservation of program behavior; write
rules and transforms according to the source language. Use the existing
`std.types.hm`, `std.semantics`, `std.transform`, and `std.passes` tools where
appropriate in those callbacks.

This directory's `model.lua` implements a simple integer/boolean/product
language and folds checked constant additions. Shiba30's typed ASDL adapter
accepts this same model/transform descriptor, publishes checked type spellings
and projects source-provenanced ASTs.
