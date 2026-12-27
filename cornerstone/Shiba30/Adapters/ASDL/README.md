# ASDL structural contracts

This adapter parses and validates an ASDL schema using
`cornerstone/ASDL`'s parser and schema model, then installs Shiba's immediate
node/child contracts plus rooted-tree validation passes. It does not execute
generated code, ASDL logistics or arbitrary refinement predicates.

```cpp
auto install = shiba30::frontend::asdl_contract(
  "module Pair { pair = Pair(identifier left, identifier right) }", "pair");
```

Representation:
* A product node kind is its declared type; a sum node kind is its selected
  constructor name. Constructors must map unambiguously to node kinds.
* The ordered child of each named field is a wrapper node of kind
  `field.<ProductOrConstructor>.<field-name>`. A missing optional field has
  an empty wrapper, a required field has exactly one value, and a sequence
  wrapper has zero or more values (`+` sequences require one or more). Attributes follow ordinary fields, with
  the same wrapper representation; this preserves the ordering of optional
  fields without ambiguity.
* A primitive leaf has the primitive name as kind, no children, and a textual
  value. Supported primitives: UTF-8 `string`, ASCII `identifier`, checked
  host-width `int`, `uint`, `size`, `usize`, finite `real`, `bool` (`true`
  or `false`). Other ASDL builtin types, generics, imports, unnamed fields,
  prologues/epilogues, logistics and refinements are rejected explicitly.
* Ranges must remain nested, rooted nodes cannot be shared or cyclic; dead
  arena storage from tree replacements is ignored.

For the example above:
```text
Pair
  field.Pair.left
    identifier "foo"
  field.Pair.right
    identifier "bar"
```

Immediate arity and field-kind constraints are registered with Shiba;
complete checks (including recursive types and literal values) run in analysis,
transform and adaptation passes. Register the validator after any custom
mutating passes in the corresponding stage. The analysis pass follows the
selected semantic model; choose no semantics if validating an untyped AST.
Embedding clients can call `validate_asdl(ctx,schema,root,error)` separately
after AST surgery. The schema must be valid; an invalid schema raises an
exception rather than silently accepting a language. Unsupported type
semantics are not claimed. A generated ASDL C/C++ AST must be projected into
this representation by the language's parser or adapter.
