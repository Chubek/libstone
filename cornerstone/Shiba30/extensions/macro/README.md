# Token-tree preparation service

A profile can use the native, language-neutral SH_PREPARE hook instead of
the C preprocessor. `<shiba30/frontend_macros.hpp>` implements bounded
C-like token-tree expansion. Register a callback by name, then select the
service with `token_macros::install`. A callback receives the balanced
(), [] or {} body, delimiter, offsets and a per-translation gensym context.
The provider recognizes only registered `name!(...)`, `name![...]` and
`name!{...}` invocations, leaving comments and quoted tokens alone. Macro
replacements are recursively expanded under depth, count and byte limits.
Generated names use a reserved prefix and are distinct from source names.

This is not a full Rust macro matcher or expansion hygiene algorithm
for arbitrary injected identifiers. Different lexical conventions can
provide their own SH_PREPARE handler. Original byte slices are mapped
to their original physical source; generated replacement bytes deliberately
have no physical edit span. The handler may implement a delimited DSL using
a trusted parser and return equivalent source; for typed AST DSL expansion,
use the parser provider or PPX extension API instead.

A profile should retain the macro registry through its context lifetime,
e.g. via `service::install_scoped` with `lifetime::hold`; its callbacks are
trusted. Existing C preprocessing remains unchanged if this service is
not selected.
