# Typed CCAMR facet callbacks

A facet may declare one callback in place of its native Pebble descriptor.
The exact CCAMR directive target identifies the entry. `v1` declares the
`dynamo.facet-callback/v1` ABI.

```lua
{!dynamo_callback#Accept:(v1)}
return {
    name = "decision", facet = "analysis", ir = "threeaddr", form = "linear",
    callback = {
        inputs = { score = "integer" },
        imports = { threshold = "integer" },
        output = "boolean",
        entry = function(input, imports) return input.score > imports.threshold end,
    },
}
```

List the file in the corresponding `[facets]` array in `Dynamo.toml`. Inspect the
ABI with `dynamo facet analysis --name decision PROJECT_DIR`; the descriptor
shows the callback target, protocol, input and import schemas, output type, and
original directive metadata. Calls require exact names, a matching protocol,
and every field in both schemas. Unknown fields and mismatched types are
refused. Types are `boolean`, signed 64-bit `integer`, and `string`. Omit
`imports` and use `function(input)` if no imports are needed.

The CLI validates the selected document against its governing project schema
and then checks the typed callback ABI in the host. A contract might contain:

```json
{
  "protocol": "dynamo.facet-callback/v1",
  "inputs": {"score": 11},
  "imports": {"threshold": 10}
}
```

```sh
dynamo facet analysis --name decision --callback Accept --allow-callback-imports \
  --contract PROJECT_DIR/contracts/decision.json PROJECT_DIR
```

The example returns `{"protocol":"dynamo.facet-callback/v1","status":"ok","value":true}`.
Imports require the explicit grant shown above: they are named, read-only
values supplied by the caller. There is no module loading. CLI result strings
must be representable as UTF-8 JSON.

## C++ host

Include `<dynamo/facet_callback.hpp>` and link `ldynamo`. Build the immutable
`Model` with `build`, inspect the signature using
`facet_callback_signature(*model.find_facet(kind, name))` after checking the
facet exists, then call `invoke_facet_callback(model, kind, name, call, options)`.
The result carries a scalar only on success. A success value is data; for
example, a `true` value in a proof facet does not prove a claim. Use the existing
proof and strict pipeline paths for proof or publication.

The callback body must contain exactly `return EXPR`. Expressions support
signed integers, booleans, strings, `nil`, field reads, parentheses,
`and`/`or`/`not`, equality, ordered integer comparison, unary minus and string
length. Only `input` and explicitly declared/granted `imports` are bound.
Validation visits both sides of short-circuit operators. Calls, constructors,
loops, mutation, captured locals, globals, and host libraries are unavailable.

The ABI accepts at most 32 fields per record, 8,192 bytes per string, and 8,192
work steps for input checking, expression validation, and evaluation. The
caller may lower string and work limits. The C++ API checks a `std::stop_token`
before invocation, during work and before returning a value. Violations and
cancellation never return a partial result. Profile loading is independently
bounded by per-source bytes, project-wide bytes, facet count, CCAMR tokens,
nesting, locals, string bytes, and long-bracket levels.

`Model::control_directives()` and `FacetDescriptor::directives` retain the
original names, optional targets, ordered parameters, source ranges, and
CCAMR statement ranges where available. Directive collision detection compares
name/target pairs within one source after folding ASCII case and dropping
underscores; it does not change the exposed spelling or lookup. Callback
bindings also refuse duplicate declarations and alternate spellings of
`dynamo_callback`.
