# PostScript Operator SDK

A host can install reviewed CCAMR source in a `Session` and expose the same
module’s name and stack effects to an editor. Register the source before opening
the session. The registry copies the source, and the session retains its
compiled program across evaluations and resets.

## Bind a host operator under a document-local name

This example registers `shop-dup` and captures the operator with PostScript
`load`. The document’s `copy-top` binding keeps the original operator even when
`shop-dup` is redefined in the user dictionary.

```cpp
#include <postscript/operator.hpp>
#include <postscript/session.hpp>
#include <iostream>

namespace ps = quoinstone::postscript;

int main() {
    ps::OperatorRegistry operators;
    operators.add(R"ccamr(
{!PSCommand#apply:"shop-dup"}
{!PSStack:"obj -> obj obj"}
local function apply(vm)
    local stack = vm.stack
    local depth = #stack
    if depth == 0 then return nil, "stackunderflow" end
    if depth >= vm.limit then return nil, "stackoverflow" end
    stack[depth + 1] = stack[depth]
    return true
end
return {name = "shop-dup", apply = apply}
)ccamr");

    const auto catalog = operators.catalog();
    for (const auto& op : catalog.complete("shop-")) {
        for (const auto& effect : op.stack_effects)
            std::cout << op.name << ": " << effect << '\n';
    }

    ps::SessionOptions options;
    options.operators = &operators;
    ps::Session session(options);
    auto result = session.evaluate(
        "/copy-top /shop-dup load def "
        "/shop-dup {pop} def "
        "false copy-top");
    if (!result.error.empty()) {
        std::cerr << result.offset << ": " << result.error << '\n';
        return 1;
    }
    std::cout << result.stack << '\n'; // false false
}
```

Link against `Quoinstone::Postscript`. A catalog is a snapshot: `entries()`
lists names in case-sensitive order, `find(name)` gives exact metadata, and
`complete(prefix)` returns matching entries in the same order. Keep the
catalog alive while using references or pointers returned by `entries()` or
`find()`. Call `builtin_operator_catalog()` for the linked interpreter's
bundled operators and their stack effects.

## Module contract

- Write one `{!PSCommand#apply:"name"}` and at least one `{!PSStack:"in -> out"}`
  immediately before the top-level local `apply` declaration. One `PSStack`
  describes one overload, with stack items listed bottom to top. Empty sides
  and variable stack effects such as `obj0 ... objn n -> array` are supported.
- Return the table `{name = "name", apply = apply}`. The exported name must
  match `PSCommand` and fit the reader's 127-byte name limit.
  `apply` receives the current VM and returns `true` on
  success or `nil, "errorname"` on failure. Use the existing VM services;
  preserve false values and composite identity. Validate operands and the
  final depth against `vm.limit` before changing the stack.
- Register each name once. `OperatorRegistry::add` throws
  `std::invalid_argument` for malformed or unbuildable source, inconsistent
  metadata, reserved runtime names, and duplicates in that registry. Session
  construction also rejects collisions with built-in operators.

Metadata describes the stack contract for humans and editors. It does not
perform operand checking or verify the operator’s behavior. The registry
accepts trusted host-provided CCAMR strings; PostScript submissions remain
guest text and receive no API to register CCAMR or access host files.

## Page labels for host extensions

A trusted operator can publish application data with
`vm.dictionary_put(vm.output_metadata, key, value)`. Use a name key and a
value representable by the [Output SDK](Runtime/OUTPUT.md). The labels are
copied into subsequent `RecordedPage` objects until the operator changes them
or the host resets the session. A label does not select a device or authorize
a job operation. See the [mock bookbinder](examples/mock-bookbinder.cpp) for
a driver that validates a custom binding label.

