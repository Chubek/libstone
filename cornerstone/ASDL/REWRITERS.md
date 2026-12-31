# Typed AST and custom rewrite SDK

ASDL supports a native C++20 typed-tree pipeline and an upgraded
`std.typed_ast` compatibility library. All custom native rewrite providers
use one lossless, bounded S-expression term representation. They are
implemented by the actual libraries in Libstone, not external executables
or substitutes.

| Provider | Engine | Policy |
|---|---|---|
| `pattern` | `third_party/sfsexp` + AST matcher | ordered bottom-up pattern/template actions, repeated variables, fixed point |
| `egraph` | `third_party/equinox-ng` | bounded equality saturation and minimum-size extraction |
| `datalog` | `novostone/Datalog` | typed facts, recursive rules, stratified negation, SMT guards, deterministic subtree replacement |
| `script` | `tourchstone/extens1bl` | CCAMR, Lazuli, Xtl; isolated sessions, single transactional submission |

See [EquinoxNG](egraph-provider.md), [Datalog](datalog-provider.md), and
[Extens1bl](script-provider.md) for rule syntax and provider limits.

## Native entry point

Standalone ASDL builds the providers by default. Existing parent builds using
ASDL only as a schema/compiler dependency remain lean; enable
`-DASDL_WITH_REWRITERS=ON` explicitly when embedding. Set it OFF for the
legacy frontend-only build. A full checkout (or all transitive dependency
paths) is required. The installed Extens1bl package may be selected via
`CMAKE_PREFIX_PATH`; otherwise CMake builds the in-tree library. Backends can
be enabled/disabled via the usual Extens1bl options.

```sh
cmake -S cornerstone/ASDL -B build/asdl -DASDL_BUILD_TESTS=ON
cmake --build build/asdl
ctest --test-dir build/asdl --output-on-failure
cd cornerstone/ASDL/examples/TypedAST
asdl-rewrite Expr.asdl rewrites/Expr.model rewrites/input.ast
asdl-rewrite Expr.asdl rewrites/Expr.model rewrites/input.ast pattern rewrites/identity.rules
asdl-rewrite Expr.asdl rewrites/Expr.model rewrites/input.ast egraph rewrites/identity.rules
asdl-rewrite Expr.asdl rewrites/Expr.model rewrites/input.ast datalog rewrites/identity.datalog
asdl-rewrite Expr.asdl rewrites/Expr.model rewrites/input.ast script ccamr rewrites/identity.lua
asdl-rewrite Expr.asdl rewrites/Expr.model rewrites/input.ast script lazuli rewrites/identity.rb
asdl-rewrite Expr.asdl rewrites/Expr.model rewrites/input.ast script xtl rewrites/identity.tcl
```

All six rewrites produce `(node expr Number integer (field value (int 42)))`.
The same script path is available through the existing driver:

```sh
asdl-run --language lazuli --model rewrites/Expr.model --input rewrites/input.ast Expr.asdl rewrites/identity.rb
```

The native tool is independent of the old Lua driver: scripts run in the
chosen Extens1bl interpreter, not vendor Lua. `asdl-rewrite --available LANG`
returns 0 if available, 77 if disabled. Old Lua logistics, schema hooks,
refinements and stdlib drivers remain operational for compatibility;
they have not been ported to the three languages.

## Typed model

The native SDK is installed as `<asdl/typed_ast.hpp>` in `ASDL::runtime`.
The model is deliberately language-specific. It never interprets a constructor
name such as Add as an arithmetic operation on its own.

```lisp
(model
 (type integer 0)
 (type boolean 0)
 (type pair 2)
 (signature expr Number integer (effects))
 (signature expr Flag boolean (effects))
 (signature expr Add integer (one left integer) (one right integer) (effects))
 (signature expr Pair (pair ?a ?b) (one first ?a) (one second ?b) (effects)))
```

A type constructor's declared arity is checked. Type variables unify across
fields; a result may instantiate a composite type using bound variables.
`one` refers to a mandatory AST child, `optional` to an optional child,
`each` to all elements of an ASDL sequence. Unbound result variables fail
(e.g. a polymorphic empty list without an explicit element type). Every
reachable node must have a signature and conform to its constructor schema,
including scalar representations, field order, cardinalities and attributes.
Executable refinements are not implicitly evaluated in the native profile:
reachable fields requiring them are rejected. Descriptive refinements remain
metadata, consistent with ASDL grammar.

Effects are inferred as the union of each signature's declared effects and
all child effects. `(effects)` explicitly declares no local effect; if
omitted, the local effect is `unknown`. Effects are names, not an ordered
effect calculus. Equality saturation requires a wholly explicitly pure
tree. Rewrites must preserve the structural and semantic root type and
root effect set. These are checks on the declared model, **not** a proof of
semantic equivalence, evaluation order, termination, binding hygiene, effects
multiplicity or arithmetic/overflow semantics. The language author chooses
sound rules, and must mark trapping or otherwise non-duplicable constructs
impure. Scope-dependent typing and dependent types require a richer model.

Source ASTs can use `_` in the semantic annotation slot to request
inference. Explicit annotations are always checked; provider-produced
annotations must be explicit and correct. The native wire AST does not encode
source locations or node identities. The Lua API retains/reconstructs ASDL
source provenance where possible.

```cpp
#include <asdl/typed_ast.hpp>
auto s=asdl::parse_file("Expr.asdl");
asdl::TypedModel model(std::move(s), model_source);
auto checked=model.check(asdl::rewrite::parse(input_source));
auto rewritten=model.apply(checked.tree,"egraph",rule_source);
```

Generic term-level providers are also public through
`<asdl/rewrite.hpp>` and can be used without the typed layer. Do not treat
raw terms as checked ASTs. Model application rechecks both the input and
proposal, returns a fresh snapshot and throws on invalid results. No tree
is partially committed. C++ results are value snapshots, not unforgeable
certificates; call `check` or `apply` before using edited snapshots.

## Canonical AST wire format

```lisp
(node expr Add integer
 (field left (node expr Number integer (field value (int 42))))
 (field right (node expr Number integer (field value (int 0)))))
```

Each node has structural type, tag (`@product` for products), semantic type
spelling (e.g. `pair<integer,boolean>`) and every schema field in declaration
order, including attributes. Values: `(nil)`, `(seq ...)`, `(int -42)`,
`(bool true)`, `(string x6869)` (arbitrary bytes as lowercase hex after x),
`(real x3ff0000000000000)` (big-endian finite binary64), or a nested node.
Integers use canonical signed decimal, unsigned fields reject negatives.
Empty string is `(string x)`. This wire format rejects quoted, escaped,
commented and non-ASCII atoms; use hexadecimal for arbitrary scalar bytes.
The parser uses sfsexp after a bounded lexical preflight, rejecting additional
roots, truncated syntax and unsupported syntax.

## Pattern/action rules

```lisp
(rules
 (rule (node expr Add integer
   (field left ?x)
   (field right (node expr Number integer (field value (int 0)))))
  ?x))
```

A variable starts with `?` and has a nonempty name. Other atoms and full list
heads match literally. Multiple uses of a pattern variable must match the
same subtree; every action variable must be bound. Actions are tree
templates, not executable source. Ordered first-match bottom-up passes repeat
to a structural fixed point; exhaustion throws. Equality saturation accepts
the same rule syntax; it treats directed matches as equality equations, then
extracts a low-cost equivalent. E-graph rules must have fixed atom list heads.
Datalog accepts its own compact S-expression rule syntax, described in
[datalog-provider.md](datalog-provider.md). Unlike pattern templates it
substitutes existing subtree references rather than creating new terms.

`Limits{nodes,depth,steps,rounds}` governs term size, depth, provider work
and iteration. Provider-specific details are in the linked documents.
Script callbacks have bounded transport, but Extens1bl does not supply
portable VM instruction or deadline quotas; scripts are trusted code or
must run in an externally bounded process. This API is not a sandbox.

## Lua compatibility SDK

Existing callback rules still work, with conservative `unknown` effects.
New declarative rules may use nested type patterns, generic variables, and
`{each=pattern}` / `{optional=pattern}` constraints for child sequences and
optionals:

```lua
local T=asdl.lib.require("std.typed_ast")
local model=T.Model{
 types={integer=0,boolean=0,pair=2},
 rules={expr={
   Number={result="integer",effects={}},
   Flag={result="boolean",effects={}},
   Add={result="integer",inputs={left="integer",right="integer"},effects={}},
   Pair={result={"pair","?a","?b"},inputs={first="?a",second="?b"},effects={}}
 }}
}
local before=model:check(root)
local after,origins=T.Apply(before,"egraph",rules)
local script_result=T.Script(after,"lazuli",ruby_source)
local result,map=T.Pipeline(before,{
 {provider="pattern",source=rules},
 {provider="datalog",source=program},
 {provider="script",language="xtl",source=tcl_source}
})
```

`checked:effects([node])`, `checked:pure([node])`, `checked:model()` and
`T.Encode(checked)` expose the new facts. Callback rules can explicitly
declare effects using `{synthesize=function(node,ctx) ... end,effects={}}`.
`T.Transform` and `T.Rewrite` retain their existing APIs and now also check
the root effect set. New provider outputs are checked against the existing
model again before becoming checked handles. Exact unambiguous original
subtrees are reused, rebuilt nodes carry conservative positional source
provenance, and the rewrite pipeline composes generated-to-input maps. The
decoder rejects forged types, fields, cardinalities, malformed scalar values
and changed root effects/types. No implicit execution of arbitrary schema
refinement hooks is performed by this layer.
