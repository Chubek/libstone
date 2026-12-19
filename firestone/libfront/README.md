# LibFront

Include `libfront/Front.hpp` from the Firestone include directory or link
`Firestone::front` in CMake. The headers require C++17 and the standard library.
All APIs live in `firestone::front`.

## Check a function and infer its result

Save this program as `demo.cpp` in the Firestone directory.

```cpp
#include "libfront/Front.hpp"
#include <iostream>

int main() {
    using namespace firestone::front;
    using B = ASTBuilder;
    auto one = B::make("int", "1");
    auto sum = B::make("add", "", {B::name("x"), one});
    auto inc = B::make("fn", "inc", {B::make("param", "x"), B::block({sum})});
    auto tree = B::block({inc, B::call("inc", {one})});
    auto report = verify(tree);
    for (const auto& error : report.errors)
        std::cerr << error.span.file << " at " << error.span.begin
                  << " " << error.message << '\n';
    if (!report.ok()) return 1;
    auto typed = elaborate(tree, report.types);
    std::cout << typed.tags.at("inferred") << '\n';
}
```

```sh
c++ -std=c++17 demo.cpp -o demo
./demo  # Int
```

## Bring a language

A parser supplies the tree. Each Node owns its kind, text, ordered children,
half-open byte span and string tags. Use `adapt` with a node description
callback and a child range callback. Use `visit` for pruning preorder walks,
`listen` for balanced enter/leave events, or `transform` for bottom-up rewrites.
The description callback must return a node with no children; the child range
callback supplies all children so that traversal limits apply to them.
`tag` merges annotations. `serialize` and `deserialize` round-trip all fields
using LF1, a byte-length-prefixed format. The default tree limits are depth 256
(root at zero) and 100000 visits. Invalid encodings throw invalid_argument.
Resource limits throw length_error. Apply a byte limit separately at input.
Adaptation, destruction, copying, and equality comparison of nodes do not recurse.

For custom syntax, extend a copy of `core_contract()` and call `verify_ast`.
Contracts check child counts, required text and optional local predicates.
Use `disambiguate` to select the unique highest ranked alternative,
`canonicalize` for kind aliases, and `ASTExtender` for recursive extensions
with an expansion budget. `desugar` lowers neg and unless. `normalize` flattens
untagged nested sequences. Lower to the following core before calling `verify`.

| Kind | Text and children |
| --- | --- |
| int, bool, string | Signed decimal 64-bit integer, true or false, or arbitrary bytes |
| name, param, import | Identifier, parameter name or module name |
| module, block, seq | Ordered items. Modules have names. Only seq shares its surrounding scope |
| fn | Name, then zero or more params and a final block |
| call | Direct function name and arguments |
| let, assign | Binding name and one value |
| return, print | One value |
| add, sub, mul, eq | Two operands |
| if, not | Condition and one or two branches for if, one Boolean for not |
| box, load, move, borrow | One operand. Move and borrow require a name |

Sibling functions are hoisted. A let becomes visible after its initializer.
The last expression supplies a block result. Empty blocks and trailing
declarations yield Unit. An if without an else yields Unit. Use blocks around
branch-local declarations. Import graphs and dependency order are explicit
utilities. The binder does not load modules.

## Use analysis results

`verify` checks shape, then binding, then inference and storage diagnostics.
It stops after structural or binding errors. Lower-level semantic passes
expect a structurally valid, successfully bound program. Rebind after edits.
The Program owns a snapshot in preorder, with root ID zero and exclusive
subtree ends. The sentinel `none` denotes a missing ID or top-level caller.
Each entry records its parent, enclosing function and resolved declaration.
Type entries use the same IDs. A function's slot holds its result type.

- `references`, `captures`, `callgraph` and `effects` use declaration IDs.
  Effects propagate over recursive direct calls to a fixed point.
- `generate` and `solve` handle first-order equality with an occurs check.
  Types include Int, Bool, String, Unit, Box and Ref. Set a node's type tag
  to a concrete type such as Box<Int>. Unconstrained variables remain visible.
  Functions are monomorphic. For explicit templates, use `instantiate` with
  whole-tag variables such as ?T and mark recursive calls with the recursive tag.
  `resolve_overload` prefers more exact argument matches and rejects ties.
  Dispatch enumeration and specialization are opt-in before binding.
- `to_dag` interns structurally equal subtrees including spans and tags.
  This preserves occurrences through ordered edges. Shared nodes confer
  no permission to eliminate effects or merge separate lexical bindings.
- `heap_graph` connects values to potential sources. `escaping` treats call
  arguments as potential escapes and merges writes and call sites. Borrow
  diagnostics can therefore reject safe calls. `lifetimes` reports lexical
  first and last direct uses. Move checking joins branches by union and
  treats function bodies separately. These checks do not model full control
  flow, aliasing through arbitrary external code or moves by callees.

## Run the focused suite

From the repository root with the Firestone build dependencies present, run

```sh
cmake -S firestone -B build/front -DFIRESTONE_BUILD_TESTS=ON
cmake --build build/front --target firestone_front_test firestone_front_analysis_regression_test firestone_front_binder_test firestone_front_contract_regression_test firestone_front_control_flow_test firestone_front_graph_regression_test firestone_front_serialization_regression_test firestone_front_transform_regression_test firestone_front_traversal_regression_test
ctest --test-dir build/front -R '^firestone\.front($|_)' --output-on-failure
```

For a standalone check, use

```sh
c++ -std=c++17 -Ifirestone firestone/tests/front.cpp -o /tmp/front-test
/tmp/front-test
```
