# jsonc — JSON with comments

Define `MULIB_IMPL_JSONC` in one C11 translation unit. Requires `data-literal` and its dependencies.

`mulib_jsonc_parse(text, length, error)` returns an owned JSON projection or NULL; destroy it with `mulib_json_destroy`. `mulib_jsonc_write(value)` returns malloc-owned text or NULL.

This is an explicitly limited literal-data profile, not a complete language implementation. See [supported syntax, test configuration and boundaries](mulib-data-literal.md).
