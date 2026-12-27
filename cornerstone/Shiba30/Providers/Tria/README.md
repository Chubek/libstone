# Tria
```cpp
auto install = shiba30::frontend::tria_parser(
    "pair", "pair = word ':' word; word = [a-z]+;", "pair");
```
This compiles a real Tria grammar once and uses `tr_document_parse` on each
translation. Each successful named rule becomes a node with its exact
prepared byte range. Leaf text is the matched source; internal text is empty.
Tria skips unnamed literal/class nodes in its named-rule tree. Consequently
AST and CST are copies of this tree, not a fully tokenized CST; callers can
retain lexemes by introducing named rules. Semantic lowering and richer AST
construction are separate profile services. The default start rule is the
first grammar definition. See [Pair.tria](examples/Pair.tria).
