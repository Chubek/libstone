# json5 — JSON5 finite-value profile

Define `MULIB_IMPL_JSON5` in one C11 translation unit. Requires `data-literal` and its dependencies.

`mulib_json5_parse(text, length, error)` returns an owned JSON projection or NULL; destroy it with `mulib_json_destroy`. `mulib_json5_write(value)` returns malloc-owned text or NULL.

This is an explicitly limited literal-data profile, not a complete language implementation. See [supported syntax, test configuration and boundaries](mulib-data-literal.md).
