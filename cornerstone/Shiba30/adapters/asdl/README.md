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

## Typed ASTs and transformation tools

Link `Shiba30::providers`, include `<shiba30/frontend_typed_asdl.hpp>`, and
build the actual `cornerstone/ASDL` runtime tool (`asdl-run`). This adapter is
available on builds with external parser support; it uses the same bounded
POSIX process transport and requires script and external execution permission.
The supplied schema is read and validated once, then its private snapshot is
used for each ASDL run.

```cpp
using namespace shiba30::frontend;
asdl_typed_options options;
options.executable = "/path/to/asdl-run";
options.schema_path = "/path/to/Expr.asdl";
options.root_type = "expr";
options.script = model_and_pass_descriptor; // trusted Lua source
// options.stdlib = "/path/to/ASDL/stdlib";  // optional runtime library root

auto model = asdl_typed_model("expr.types", options);
auto rewrite = asdl_transform(options, SH_TRANSFORM);
// Register model in role::semantic and rewrite as an additive transform
// service in a language profile; the registry retains installer lifetimes.
```

The parser's AST must use the existing ASDL wrapper representation, with empty
text on constructors and wrappers. The descriptor script returns a table
`{model=<std.typed_ast Model>, transform=function(root, checked) ... end}`.
A pure model needs only the `model` field. See
[`cornerstone/ASDL/examples/TypedAST`](../../../ASDL/examples/TypedAST/README.md)
for a schema and model/transform that use native typed reflection and
`std.rewrite` to fold integer additions. The typed plugin allows parameterized
semantic type constructors and explicit language rules. The model adapter
publishes the canonical type spelling for every constructed ASDL node on the
existing Shiba semantic API. Primitive fields and field wrappers are
structural representation, not separate semantic expressions.

The transform adapter executes `std.typed_ast.Transform`, checks its result
with the same model, and requires preservation of the root's structural and
semantic types. Every reachable resulting native node is checked before its
projection; C++ independently validates the output protocol, structural ASDL
shape, source boundaries, primitive encodings and origin IDs before setting the
Shiba AST root. The frontend CST is unchanged. Generated ASDL nodes must use an
input node (e.g. `asdl.make("expr","Number",{value=42},old)`) as location origin.
Preserved primitive spellings and wrappers retain their old spans; generated
nodes/fields are anchored at an explicit original node. Spans widen if
children are relocated. An optional synchronous `options.on_transformed`
callback receives the old-to-new arena identity mapping for every published
node (including wrapper/primitive leaves). These are prepared source spans,
not an assertion that generated text exists in the physical input.

The ASDL runtime's integer representation is signed 64-bit, including
nonnegative `uint` and `usize` inputs. Real values are finite binary64.
The adapter accepts the same named, nongeneric, nonexecutable structural schemas
as the original wrapper validator. Script or transform failure aborts the
translation; no native code is generated. The extension's transport is
bounded but is **not an OS sandbox**: only choose trusted schema, executable,
library and model/pass scripts. Structural type checks and preservation of one
declared semantic root type do not prove behavioral equivalence.
