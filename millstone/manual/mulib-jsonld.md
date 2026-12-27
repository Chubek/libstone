# jsonld — offline local-context JSON-LD expansion profile

Define `MULIB_IMPL_JSONLD` and `json` dependencies. `mulib_jsonld_expand` reads
JSON then expands supported node objects into an owned JSON array of expanded
nodes. Supports one inline local context containing string term-to-IRI mappings,
`@vocab`, simple prefixes whose IRI ends in `/`, `#`, or `:`, explicit `@id`,
`@type`, scalar values, explicit `@value` with optional `@language`/`@type`, ID
references and property arrays. Top-level `@graph` may be combined with inline
context. Collisions between expanded properties are rejected. Duplicate raw
JSON keys follow the existing JSON parser's documented semantics. All lexical
number values use its binary64 representation. The write function validates and
normalizes this same node profile before emitting malloc-owned JSON.

This is not a full JSON-LD 1.1 expansion, framing or RDF dataset conversion
algorithm: remote contexts, context recursion/overrides, arbitrary term
configuration, containers, maps, list/set semantics, keyword aliases, reverse
properties, nested node generation, null projection, language normalization,
blank-node canonicalization, complete URI validation and compaction are not
implemented. No network/filesystem I/O, and input is bounded to 16 MiB.
`tests/test-data-exchange-text.c` checks local expansion and rejected remote
contexts.
