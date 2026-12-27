# Text exchange format support ledger

The data exchange family combines existing independent Millstone kernels and
new literal/profile-specific kernels. No new representation is imposed on
existing JSON, XML, or S-expression consumers.

| Format | Header | Actual scope |
|---|---|---|
| JSON | `mulib-json.h` | Existing owned UTF-8 RFC8259 syntax reader/writer, finite binary64 DOM |
| YAML | `mulib-yaml.h` | Existing YAML 1.2-style configuration subset and writer; not full YAML |
| TOML | `mulib-toml.h` | Existing TOML 1.0-style configuration subset and writer; not full TOML |
| XML | `mulib-xml.h` | Existing owned UTF-8 DOM reader/writer; ASCII names, no namespace resolution or external entities |
| S-expression | `mulib-sexpr.h` | Existing list/atom owned tree, rendering; reads one expression with consumed position |
| INI | `mulib-ini.h` | Existing callback parser plus individual entry writer; trimmed values, no multiline/escape/interpolation |
| CSV | `mulib-csv.h` | Existing callback row reader plus CRLF quoted row writer |
| TSV | `mulib-tsv.h` | Existing raw field iterator plus raw row writer; no quoting or escaping |
| JSONC, JSON5, EDN, RON, HOCON, CUE, Nix, Ion text | Distinct wrappers over `mulib-data-literal.h` | [Literal profiles and boundaries](mulib-data-literal.md); not full language grammars |
| KDL | `mulib-kdl.h` | [KDL v2 node profile](mulib-kdl.md) preserving children, args and properties |
| SYLK | `mulib-sylk.h` | [Sparse cell profile](mulib-sylk.md), not a spreadsheet-formula engine |
| LDIF | `mulib-ldif.h` | [Content records and strict base64](mulib-ldif.md), no network |
| N-Triples, N-Quads, Turtle | `mulib-rdf-text.h`, distinct format wrappers | [Lexical statement profiles](mulib-rdf-text.md), Turtle line subset and prefix events |
| JSON-LD | `mulib-jsonld.h` | [Local inline-context expansion](mulib-jsonld.md), no network or full JSON-LD algorithms |

The counterpart to each parser is a writer for its documented representable
subset; source spelling, type distinctions and comments may be lost. Callback
readers may have emitted earlier records before encountering a later malformed
record; callers needing transactional semantics should stage callback results.
This ledger does not claim complete conformance to each source specification.
