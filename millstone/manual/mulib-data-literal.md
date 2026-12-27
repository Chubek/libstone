# data-literal: finite textual exchange profiles

These kernels are deliberately **literal-data projections onto MuLIB's existing
owned JSON DOM**, not complete implementations of the source languages. They
are primarily useful for application configuration and exchange of finite data.
Applications requiring arbitrary precision, original lexical forms, rich types,
references, or language evaluation must use a richer model/processor. No
filesystem/network lookup, evaluation, or external subprocess is performed.

## Integration

In one C11 implementation TU define `MULIB_IMPL_PARSEC`, `MULIB_IMPL_STRBUF`,
`MULIB_IMPL_UTF8`, `MULIB_IMPL_JSON`, `MULIB_IMPL_DATA_LITERAL`; optionally
`MULIB_IMPL_JSONC`, `MULIB_IMPL_JSON5`, `MULIB_IMPL_EDN`, `MULIB_IMPL_RON`,
`MULIB_IMPL_HOCON`, `MULIB_IMPL_CUE`, `MULIB_IMPL_NIX`, `MULIB_IMPL_ION_TEXT`.
Include the selected header. No switches are enabled implicitly. The JSON
parser's existing dependencies and numeric semantics apply. C++ consumers
include declarations without implementation macros. Result trees are owned;
release with `mulib_json_destroy`. Writers return malloc-owned strings. The
error object reports byte offset, line and column (one-based line/column).
Duplicate object keys are rejected, including equal decoded keys.

## Profiles

| Header | Supported literal syntax | Deliberate limitations |
|---|---|---|
| `mulib-jsonc.h` | JSON values plus `//` and `/* */` comments | Trailing comma not accepted; normal JSON escapes only; not a syntax-preserving CST |
| `mulib-json5.h` | Comments, ASCII identifier keys (`_`, `$`, ASCII letters/digits), single/double quoted strings, trailing commas, finite signed/hex/leading/trailing-point numbers, `\\xNN`, `\\v`, `\\0` and ASCII line continuation | Nonfinite values and large hex integers (>2^53−1) rejected; Unicode identifier properties/escapes, broad ECMAScript whitespace, Unicode line continuations and arbitrary-precision numbers not implemented |
| `mulib-edn.h` | String-key maps, vectors, finite numbers, booleans, `nil`, semicolon comments, whitespace/comma separators | Keywords/symbols, non-string keys, lists, sets, ratios, tagged values, arbitrary precision not implemented |
| `mulib-ron.h` | String-key maps, named-field tuples with ASCII keys, arrays, numbers, booleans, `None` | Tuples are projected as objects; options other than `None`, enum variants, named structs, extensions, raw strings, Unicode-brace escapes, typed/suffixed numbers and nested comments not implemented |
| `mulib-hocon.h` | Braced or unwrapped root object, quoted/simple identifier keys, `:` or `=`, comma/newline separators, arrays, finite JSON literals, `#`/`//` comments | No substitutions, unquoted string values, string concatenation, dotted paths, merge, includes, durations or multiline strings |
| `mulib-cue.h` | Braced or unwrapped root object, quoted/simple identifier labels, JSON-compatible scalar/array values, comma/newline separators, `//` comments | No constraints, unification, references, definitions, comprehensions, optional fields, interpolation, packages, imports or evaluation |
| `mulib-nix.h` | Braced attribute sets, simple key or quoted key, `=` assignment and terminal `;`, whitespace-separated lists, finite scalar literals, `#`/block comments, restricted double-quoted strings | No expressions, interpolation (literal escaped `\\${` supported), path/URI literals, functions, recursive attribute sets, `let`, `inherit`, evaluation or imports |
| `mulib-ion-text.h` | Structs with quoted/ASCII identifier keys, list literals, finite JSON-style numbers, booleans, untyped null, JSON-style strings, comments | No symbol values/tables, typed nulls, S-expressions, LOBs, annotations, decimal fidelity, timestamps, long strings or duplicate struct fields |

Numbers use the existing JSON binary64 representation. Decimal values and large
integers may round; exact source spelling and distinctions between numeric source
kinds are not retained. RON struct-vs-map distinctions are not retained. The
writers emit the corresponding literal subset, not original syntax. EDN writes
`nil`, whitespace-separated string-key maps/vector entries; RON writes `None`
and string-key maps; Nix writes braced `key=value;` attribute entries and lists.
The writer rejects unrepresentable controls in Nix/RON strings. All parse inputs
are length-delimited; the default maximum source size is 16 MiB, depth 64 and
value count 100000. These macros can be defined before the implementation include.
The JSON parser also has its own bounds. The serializer limits recursion and
rejects output exceeding 16 MiB. Output is not a canonical signature encoding.

## Example and verification

```c
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_JSON
#define MULIB_IMPL_DATA_LITERAL
#define MULIB_IMPL_JSON5
#include "mulib-json5.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    const char *s = "{version:0x2a, title:'Example',}";
    mulib_json_t *v = mulib_json5_parse(s, strlen(s), NULL);
    assert(v && mulib_json_numeric(mulib_json_get(v,"version")) == 42);
    char *wire = mulib_json5_write(v);
    assert(wire); free(wire); mulib_json_destroy(v);
}
```

Run `make build/test-data-literal && ./build/test-data-literal` from `millstone/`
or `cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-data-literal.c -lm -o /tmp/test-data-literal`.
Tests include one round-trip per profile, lexical extensions and explicit
rejections for unsupported values, duplicate keys, invalid escapes and syntax.
