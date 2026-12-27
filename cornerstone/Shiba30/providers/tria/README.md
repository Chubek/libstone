# Tria
```cpp
auto install = shiba30::frontend::tria_parser(
    "pair", "pair = word ':' word; word = [a-z]+;", "pair");
```
This compiles a real Tria grammar once and uses `tr_document_parse` on each
translation. Each successful named rule becomes an AST node with its exact
prepared byte range. Leaf text is the matched source; internal text is empty.
Tria skips unnamed literal/class nodes in its named-rule tree. The concrete
syntax tree preserves these gaps as `tria.raw` leaves, including delimiters,
punctuation and trivia. Concatenating CST leaf text in source order exactly
reconstructs the prepared input. This is a byte-lossless CST, not a universal
token classification; name rules that need finer token structure. Semantic
lowering and richer AST construction are separate services. The default start
rule is the first grammar definition. See [Pair.tria](examples/Pair.tria).

## Grammar modules and inheritance

```cpp
#include <shiba30/frontend_grammar.hpp>
using namespace shiba30::frontend;
tria_grammar_registry g;
g.add({"base", "atom = [0-9]+; expr = atom;", {}, {}});
g.add({"extended", "expr = atom ('+' atom)*; entry = expr;",
       {"base"}, {"expr"}});
auto install = g.parser("calc", "extended", "entry");
```

A module has a unique name, source, ordered imports and explicit override names.
The composition registry resolves imports before compiling with Tria. A module
may override an imported rule by spelling its name in `overrides`; implicit
duplicate declarations, unused overrides, ambiguous sibling imports, missing
dependencies and import cycles fail before parser installation. A diamond
sharing the exact same declaration is accepted once. Anonymous modules do not
read arbitrary files; an embedder supplies their bytes. The assembled result
exposes the actual start rule and rule-to-module provenance via `compose`.
The root's first local declaration is the default start; import-only roots must
state a start rule. Tria retains its ordered PEG choices and checks references,
recursion and other grammar consistency when the resulting source is compiled.
Use module-local unique rule names where multiple independently developed
grammar extensions coexist. Composition does not claim semantic macro hygiene.
