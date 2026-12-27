# MLVM frontend IR export

This is an output adapter, not an MLVM backend, interpreter or native-code
generator. Link the optional SDK target `Shiba30::frontend_ir` and include
`<shiba30/frontend_ir.hpp>`. The target compiles the actual MLVM dialect
registry and flat syntax verifier with Tria. It does not depend on the MLVM
CLI, execution engine, or the rest of the compiler toolchain.

## Export and verify

1. Obtain a parsed and transformed frontend context and describe the source
   AST using a Firestone LibFront `Contract`. Call
   `frontend_ir::export_ast(c, contract, prepared_filename)`. This yields a
   verified tree and an owning source snapshot. It also checks source spans,
   node identity, tree shape, and bounded traversal.
2. Select a language-specific lowering function. Only after the frontend has
   established the relevant semantics should that function map expressions to
   the provided scalar dialect (or a language-specific dialect).
3. Build typed SSA operations, supplying named results and operands, literals,
   and either a reachable source AST ID or an explicit synthetic reason.
   Call `export_mlvm(registry, operations, snapshot.source())`.
4. The resulting immutable `verified_module` contains canonical MLVM text,
   parsed typed operation records, effects, and source provenance. The text
   is independently parsed against the actual MLVM registry before success is
   returned. A file may also be checked with `verify_mlvm_text` given an
   explicitly supplied source snapshot and operation origins.

For example, after exporting a language's checked AST:

```cpp
namespace ir = shiba30::frontend_ir;
ir::dialect_registry registry;
const auto synthetic = ir::origin::synthetic("frontend result");
auto out = ir::export_mlvm(registry, {
    {"shiba.i64_const", {"%v"}, {}, {"42"}, ir::origin::from(literal_node_id)},
    {"shiba.ret_i64", {}, {"%v"}, {}, synthetic}
}, snapshot.source());
// out.text() is the MLVM module. out.operations() has typed IR and provenance.
```

The builtin `shiba` dialect is intentionally small: i64 bitvector wrapping
add/sub/mul, signed div/rem with trap effect (zero divisor or signed overflow),
equality, signed comparison, Boolean constants, eager select, and returns.
It is **not** an implicit C, Scheme, or Pascal arithmetic model.

Custom dialects are declared using `dialect_schema` and `operation_schema`:

```cpp
registry.add({"demo", {
    {{"demo.const", {}, {"demo.t"}, 0, 0, {"pure"}}, {ir::literal_kind::unsigned64}},
    {{"demo.write", {"demo.t"}, {}, 0, 0, {"io"}}, {}}
}});
```

Descriptors describe exact operand/result types, effects and literal domains.
MLVM checks SSA definition uniqueness, defined-before-use, operation signatures
and types; Shiba adds exact literal arity, bounded integer/Boolean/finite
binary64 validation, and source origin checks. Custom effect names are allowed
subject to MLVM's registry rules. Descriptor declarations are supplied by the
trusted profile, not derived as facts from arbitrary code.

## Composition with a language profile

Use a scoped lowering service when the profile should emit MLVM as a Shiba
graph/linear target (the scoped callback state remains alive throughout the
translation):

```cpp
namespace fe = shiba30::frontend;
namespace ir = shiba30::frontend_ir;
fe::service s{"my.mlvm", fe::role::lowering, {"my.parser"}};
s.install_scoped = [](sh_context* c, fe::lifetime& owner) {
    return owner.make<ir::graph_adapter>(my_verified_lowering)->install(c);
};
profiles.add_service(std::move(s));
// Bind role::lowering to "my.mlvm" in the profile.
```

The callback receives a const context and returns a verified module. Publishing
uses Shiba's graph IR with one instruction per operation, operand edges and
explicit effect annotations, not native machine code. A standalone MLVM file
is returned by `verified_module::text()`. The named prepared source file
should be distinct from the original if a reader/preprocessor changed bytes;
logical file/line is recorded when the native context exposes it. The source
snapshot can outlive its context for inspection, but publication requires the
originating still-live context and unchanged source/translation revision.

## Limits

The upstream MLVM syntax verifier supports flat SSA only; nonzero region or
successor descriptors fail closed. There is no implicit lowering of general
AST nodes, language arithmetic rules, multi-block control flow, lexical
closures, memory, or foreign calls. Custom flat operation schemas support
such extensions only as explicit typed operation declarations, with no claim
of executable semantics. Verification establishes declared structural
contracts, not whole-program semantic equivalence.
