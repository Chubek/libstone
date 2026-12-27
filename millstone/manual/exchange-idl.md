# Data exchange schemas and interface descriptions

Millstone already ships source compilers for ASDL and WebIDL and a WIT flat
record generator. The schema kernels introduced here keep those tools, add
standalone parsers and reflection for several other dialects, and provide
validation and evolution APIs. They are **bounded subsets**, not universal
implementations of every respective specification.

## Native APIs and integration

| Header | Implementation switch | Direct includes | Operation |
|---|---|---|---|
| `mulib-record-idl.h` | `MULIB_IMPL_RECORD_IDL` | standard C | Fixed-capacity flat record descriptors; dialect parser, schema checks and compatibility |
| `mulib-proto3-schema.h` | inline + RECORD_IDL | record-idl | Proto3 message and reservation declarations |
| `mulib-thrift-idl.h` | inline + RECORD_IDL | record-idl | Thrift explicit-requiredness struct declaration |
| `mulib-asn1-schema.h` | inline + RECORD_IDL | record-idl | ASN.1 single SEQUENCE in a module |
| `mulib-wit-schema.h` | inline + RECORD_IDL | record-idl | WIT record declaration fragment |
| `mulib-cddl.h` | `MULIB_IMPL_CDDL` (validation) + RECORD_IDL | record-idl, json | CDDL fixed-map schema, JSON projection validator |
| `mulib-avro-schema.h` | `MULIB_IMPL_AVRO_SCHEMA` | record-idl, json | Avro flat record schema and reader/writer resolution |
| `mulib-json-schema.h` | `MULIB_IMPL_JSON_SCHEMA` | json | JSON Schema structural validation |
| `mulib-xml-schema.h` | `MULIB_IMPL_XML_SCHEMA` | optional libxml2 | XSD 1.0, Relax NG XML syntax, restricted Schematron |

For JSON-dependent kernels also define `MULIB_IMPL_JSON`,
`MULIB_IMPL_PARSEC`, `MULIB_IMPL_ARENA`, `MULIB_IMPL_STRBUF`, and
`MULIB_IMPL_UTF8` in the chosen implementation translation unit; link `-lm`.
Record schemas contain their own fixed-size strings and descriptors, with no
retained allocations or input references. The parser accepts byte spans, needs
no NUL, limits input to 1 MiB, and limits fields and reservations to 128 each.
It parses into temporary storage and only commits on success. Error messages
are static; offset is a byte offset. Keep large schema values on the heap if
stack space is tight. The check API verifies structural invariants, not
arbitrary user-edited descriptor grammar or full semantic equivalence.

### Textual IDLs

* Proto3: explicit syntax declaration; optional dotted package; one
  top-level message; scalar fields with implicit, optional or repeated
  presence. Explicit tag numbers in 1..536870911, excluding 19000..19999.
  Reserved names and nonoverlapping ranges (including `to max`); duplicate
  fields or conflicting reservations are rejected. No imports, nested
  messages, enum, map, oneof, groups, custom options, services, proto2,
  editions, or codegen. Existing `mulib-protobuf.h` is the independent wire
  field codec; descriptor parsing alone does not encode or decode messages.
* Thrift: one struct, explicit decimal IDs 1..32767, explicit required or
  optional, scalar or one-level list of scalars. No implicit default
  requiredness, consts/default expressions, negative/automatic IDs, typedefs,
  maps/sets, includes, services, exceptions, or recursive structs.
* ASN.1: `Example DEFINITIONS ::= BEGIN Person ::= SEQUENCE { age INTEGER,
  name UTF8String OPTIONAL } END`. One sequence, scalar types BOOLEAN, NULL,
  INTEGER, REAL, UTF8String, IA5String, PrintableString, NumericString,
  VisibleString, GeneralizedTime, UTCTime, OCTET STRING, BIT STRING.
  Ambiguous optional members sharing a possible next universal tag are rejected.
  No tags, constraints, extension markers, defaults, module imports,
  choices, sets, sequence-of, or encoding rules. BER/DER/PER belong to
  separate wire codecs.
* WIT: record fragment (not a whole package). Scalar bool/u8/s8/u16/s16/
  u32/s32/u64/s64/f32/f64/char/string, list<T>, option<T>, option<list<T>>.
  Kebab-case lowercase IDs optionally beginning with WIT percent escape.
  No world/interface/package declarations, handles, resources, functions,
  custom/recursive types, nested containers other than the listed shape,
  or component-model ABI lowering. Existing `mulib-wit.h` generates record
  fragments; it is unaffected.
* CDDL: one root fixed text-key map with mandatory entries or `?`
  optional entries, simple identifiers, comma separators, scalar prelude
  names int/uint/nint/number/float/float16/float32/float64/tstr/text/bstr/
  bytes/bool/null/nil/any. `mulib_cddl_validate_json` checks the JSON-visible
  subset (int, uint, nint, number, tstr, text, bool, null, nil, any) and
  rejects extra keys. Byte strings and float-width-specific CDDL types
  cannot be validated from a JSON tree: return -1 rather than guess.
  Integers outside +/- (2^53-1) are also unsupported in the JSON projection.
  No alternation, controls, tags, reusable rules, arrays, generic parameters,
  or group expressions.

### Avro

`mulib_avro_schema_parse` uses the owned Millstone JSON DOM and supports a
single record with primitive fields, one-level arrays of primitives, two-way
nullable unions with preserved branch order, namespace and fullname rules,
documentation metadata, and checked default values. A field default is a
**reader evolution default**, not permission to omit a field from the writer
encoding. It remains a required writer field. Numeric defaults for Avro long
are conservatively limited to the exact safe JSON integer range, and
normalized JSON defaults must fit the descriptor's 256-byte array. For Avro
bytes defaults, Unicode code points outside 0..255 are rejected. This model
uses Avro 1.12's default matching against a union branch. Extra schema
properties, aliases, logical types, named type references, recursive/nested
records, fixed, enum, map, nonnullable/multiway unions, and custom metadata
are rejected rather than discarded. The source JSON parser has its existing
binary64 number model and last-wins duplicate-key behavior; no source-level
duplicate-key certification is claimed.

`mulib_avro_schema_resolve` is a reader/writer schema-level checker for the
supported flat subset. It supports the primitive promotions int->long/
float/double, long->float/double, float->double, bytes/string, array element
promotion, reader-only fields with defaults, and writer-only fields ignored
by the reader. Union branches are conservatively required to match exactly
including order. The bytes->string promotion is type-level; a wire decoder
still has to check individual strings' UTF-8. This does not read Avro binary
or perform runtime default insertion.

### Schema evolution

`mulib_record_schema_compatible(writer, reader, policy, error)` is
directional and conservative. It compares exact declared types, field
cardinality/presence/nullability, IDs and names. New mandatory reader fields
without defaults are rejected. Number reuse or renaming numbered fields is
rejected even where a wire format permits renaming. With
`MULIB_RECORD_READER_IGNORES_UNKNOWN` the caller explicitly states that a
reader accepts removed unknown fields; Avro naturally ignores writer-only
fields. `MULIB_RECORD_REQUIRE_RESERVED_REMOVALS` additionally requires
removal of Protobuf numbered fields to reserve the removed ID in the new
message. A previous reservation cannot be reused. For WIT and ASN.1,
positional record shape/order must remain the same (and ASN.1 member optionality cannot change); a result of compatible
is not a universal proof of ABI or transfer syntax compatibility.

The checker does not advertise preservation of unknown wire bytes: that
belongs to the wire/message codec, not declaration compatibility. It does
not infer transitive migrations, aliases, or default application.

## JSON Schema 2020-12 structural subset

`mulib_jschema_validate(schema, instance, limits, error)` accepts owned
JSON DOM values as borrowed inputs. Result 1 means valid, 0 invalid, -1
schema error/unsupported keyword, and -2 budget exhaustion. It preflights
every schema branch before evaluation, so unsupported assertions cannot
silently disappear just because an instance does not select that branch.

Supported assertions:

* Boolean schemas; type (including integer and type arrays), const, enum.
* minimum/maximum/exclusiveMinimum/exclusiveMaximum; multipleOf only with
  positive integer divisor representable as a safe binary64 integer.
* minLength/maxLength in Unicode code points, minItems/maxItems,
  uniqueItems, prefixItems and items, contains/minContains/maxContains.
* properties, required, additionalProperties, minProperties/maxProperties,
  propertyNames, dependentRequired/dependentSchemas.
* allOf/anyOf/oneOf/not/if/then/else; root `$defs`, local `$ref` to root
  or a single direct root definition using RFC 6901 tilde escapes (no
  percent-encoded pointers or arbitrary nested paths).
* Optional exact 2020-12 `$schema`; title, description, $comment, default,
  examples, deprecated, readOnly, writeOnly are annotations. Defaults are
  **not** inserted during validation.

Unknown keywords are errors, including common unsupported validators
pattern, patternProperties, format, unevaluatedItems/Properties, and
dynamic references. Fractional multipleOf is unsupported because the JSON
DOM uses binary64 instead of exact decimal lexical numbers. Numeric
semantics are those of the DOM; full arbitrary-precision JSON numeric
validation is not claimed. A depth limit (default 64, capped 128) and step
budget (default 1,000,000) bound recursive evaluation, equality comparisons
and invalid recursive refs. No remote retrieval.

## Optional native XML validators

Use `mulib-xml-schema.h` with libxml2 development files and a libxml2 build
with XSD, RELAX NG and/or Schematron enabled. The adapter exposes reusable
compiled schema handles, with a separate per-call validation context.
XSD means libxml2's XML Schema 1.0 implementation; Relax NG means XML syntax,
not compact syntax. Schematron is restricted to standalone patterns with a
nonempty id/name, rules with context, assertions and reports with a test,
namespace declarations and titles; XPath 1.0, no phases, abstracts, rules
from other sources, XSLT extensions or unsupported element/attribute forms.
Schematron reports count as violations in the libxml2 backend.

All accepted inputs are memory spans, max 4 MiB each, forced UTF-8, no
NULs, DTDs or entity expansion. External imports/includes/override/
redefine/externalRef are rejected before schema compilation. Parsing uses
NONET and no XInclude/DTD loading/HUGE/recovery options. Element-tree depth
and node count are capped at 128 and 100000. The adapter does not install
global resource loaders, and does not sandbox libxml2 or impose CPU/time
budgets on its native validation internals. Use a resource-limited process
for adversarial schemas (regular-expression or XPath complexity, for
example). Existing process-global libxml2 diagnostics can receive compiler
errors for Schematron; no global callbacks are changed by this adapter.

Validation outcomes distinguish valid, nonconforming instance, malformed
schema/document, explicit structural limits, and backend error. Link via:

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -Ikernels \
    $(pkg-config --cflags libxml-2.0) tests/exchange-xmlschema-native-test.c \
    $(pkg-config --libs libxml-2.0) -o /tmp/test-xmlschema
/tmp/test-xmlschema
```

## Existing ASDL and WebIDL

Use existing [ASDL](mulib-asdl.md) for Zephyr modules, sums/products and
attributes, source reflection, S-expression/YANTLR/C99 generation; and
[WebIDL](mulib-webidl.md) for the existing source compiler and AST/CST,
CodeYAML/C99/MicroJS bindings. They already parse considerably more than a
flat record. Their existing grammar and output limitations remain. The
new record model intentionally does not erase their constructors or
interface semantics by forcing them into a common record.

## Verification and references

```sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels \
    tests/test-exchange-idl-json-schema.c -lm -o /tmp/test-jschema
/tmp/test-jschema
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels \
    tests/test-exchange-idl-record-schemas.c -lm -o /tmp/test-record-idl
/tmp/test-record-idl
cc -std=c11 -O1 -g -fsanitize=address,undefined -Ikernels \
    tests/test-exchange-idl-fuzz.c -o /tmp/test-idl-fuzz
ASAN_OPTIONS=detect_leaks=0 /tmp/test-idl-fuzz
```

Primary format specifications:

- [JSON Schema 2020-12 Core](https://json-schema.org/draft/2020-12/json-schema-core)
  and [Validation](https://json-schema.org/draft/2020-12/json-schema-validation)
- [CDDL RFC 8610](https://www.rfc-editor.org/rfc/rfc8610)
- [Protobuf Proto3 specification](https://protobuf.dev/reference/protobuf/proto3-spec/)
- [Thrift IDL](https://thrift.apache.org/docs/idl)
- [Avro 1.12 specification](https://avro.apache.org/docs/1.12.0/specification/)
- [WIT design](https://github.com/WebAssembly/component-model/blob/main/design/mvp/WIT.md)
- [libxml2 API](https://gnome.pages.gitlab.gnome.org/libxml2/html/)
