# rdf-text — RDF lexical statement codecs

Define `MULIB_IMPL_RDF_TEXT`, `MULIB_IMPL_UTF8`, and `MULIB_IMPL_STRBUF`. Optional
named wrappers: `MULIB_IMPL_NTRIPLES`, `MULIB_IMPL_NQUADS`, `MULIB_IMPL_TURTLE`.
The parser emits borrowed lexical terms, preserving delimiters and escape
spellings. It validates UTF-8 globally, Unicode escape scalar ranges, IRI token
forbidden characters, literal escape sequences, language-tag lexical syntax,
datatype suffixes, and term position (predicate IRI, subject/graph IRI or blank
node). N-Quads accepts both triples and explicit graph terms. Absolute IRI
syntax is checked at lexical level (colon required) but full RFC3987 IRI
validation is not performed. Blank-node labels are an ASCII subset. No RDF
inference, URI normalization, datatype semantics, graph canonicalization,
blank-node isomorphism or Unicode PN_CHARS grammar.

The Turtle reader is a deliberately line-oriented subset: one triple or
`@prefix ex: <IRI> .` declaration per physical line, explicit IRIREFs, ASCII
prefixed names, `a` predicate abbreviation, blank-node labels and simple quoted
literals with optional language/datatype. Prefix events are delivered to the
caller for name resolution; it is responsible for scope/undefined prefixes and
relative IRI resolution. No `@base`, numeric/boolean literals, predicate/object
lists, collections, bracketed blank nodes, nested RDF-star, multiline syntax or
long strings. The writer validates each token against its declared kind and
serializes a single statement; it rejects prefixed terms (supply expanded
IRIREFs). Output is owned by the caller. Callback effects are not rolled back on
later syntax failure. Max input 16 MiB. Test: `tests/test-data-exchange-text.c`.
