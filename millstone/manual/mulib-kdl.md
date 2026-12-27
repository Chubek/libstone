# kdl — KDL v2 literal node profile

`MULIB_IMPL_KDL` requires `json` and `strbuf` and their dependencies. The parser
returns an owned array of nodes; each node has four fields: `name` (string),
`arguments` (array), `properties` (object), `children` (node array). Supports
ASCII identifiers/bare strings, double-quoted JSON-compatible restricted escape
strings, finite JSON numbers, KDL v2 `#true`, `#false`, `#null`, duplicate-free
properties, brace-delimited children, semicolon/newline terminators, and line
comments. No KDL v1 compatibility, typed/tagged values, raw/multiline strings,
Unicode-brace escapes, arbitrary-precision numeric forms, slash-dash comments,
block comments, arbitrary Unicode identifiers or syntax-preserving AST. Finite
numeric data is projected to binary64. `mulib_kdl_write` validates the four-field
node model, emits quoted names, arguments, properties and nested children, and
returns malloc-owned text. Empty documents are supported. Input bound 16 MiB,
node count 100000, depth 64. Test `tests/test-data-exchange-text.c`.
