# Typus type maps

`typus_typemap.py` converts the checked JSON export into a name-indexed map for
other tools. It is separate from the Typus executable and requires Python 3.

```sh
./typus typemap examples/Types.typ --target python > python-map.json
python3 typus_typemap.py --book examples/Types.typ > types-map.json
python3 typus emit examples/STLC.typ | python3 typus_typemap.py > stlc-map.json
python3 typus_typemap.py --export existing-export.json > map.json
python3 typus_typemap.py --book examples/Types.typ --target python > python-map.json
```

`--book` runs the adjacent `typus` executable with `emit`; imports and validation
are handled by Typus. The other modes accept an existing export without rechecking
it. Errors are written to stderr with nonzero exit status.

Version 1 has `format: "typus-typemap"`, `version: 1`, the exported `module`,
and `symbols`, an object keyed by declaration name. Each symbol contains the
exported `kind`, `type`, `body`, `attributes`, and any additional declaration
fields. Types and bodies retain Typus's JSON expression trees verbatim; for
example, `["pi", "_", "Int", "UserId"]` is a function type. `metadata` holds
all other top-level export fields, such as subtypes, refinements, equations and
rules. All declarations are indexed, including definitions, constructors,
projections and eliminators, not only declarations whose kind denotes a type.

The base map adds no built-in declarations that `emit` omits. Imported
declarations share the export's namespace and do not retain source provenance.
The converter validates the indexing envelope and duplicate names, not expression
semantics. Consumers should check the format and version before using a map.

## ABI mappings

`--target c`, `--target lua`, `--target python`, or `--target ruby` adds a
top-level `abi` object containing `target` and `types`. The Python entry point
is `make_typemap(export, target=None, *, xbind_typedefs=None)`. The default
without a target preserves the base map. An absent key in `abi.types` means
no supported representation is specified for that type; the original symbol
and expression are still available in the base map.

| Typus type | C boundary type | Lua | Python | Ruby |
| --- | --- | --- | --- | --- |
| `Bool` | `_Bool` | `boolean` | `bool` | `true_or_false` |
| `Float64` | `double` (IEEE binary64) | `number` | `float` | `Float` |
| `String` | borrowed `const char *` | `string` | `str` | `String` |
| `Unit` | `void`, return position only | `nil` | `None` | `nil` |
| Explicit `signed` / `unsigned` primitive | `intN_t` / `uintN_t` from `<stdint.h>` | `integer` | `int` | `Integer` |
| Explicit `float` primitive | `float` (IEEE binary32) or `double` (IEEE binary64) | `number` | `float` | `Float` |

A primitive must be declared as `Type` and have both `repr` and `bits`. Integer
widths are 8, 16, 32, or 64. Float widths are 32 or 64; optional `fraction` and
`exponent` must match the IEEE format (23 and 8 for binary32, 52 and 11 for
binary64). `endian` defaults to `native`; valid explicit `little` and `big`
representations are left unmapped because the language target supplies no
machine byte order. Optional `align` is an alignment requirement in bytes, a
power of two no larger than the scalar's size on an 8-bit-byte target. The map
does not validate machine layout: check exact-width type availability, float
format, and any required alignment against the destination compiler and ABI.
Malformed or unsupported explicit sizes and attributes fail ABI export with
the primitive's name in the diagnostic.

Each entry contains `c`, plus any relevant representation fields from above
and `header` where a C header is required. Language maps add `native` and use
XBind's `*-Default.sexpr` data, with `--xbind-typedefs DIRECTORY` available when
the tables are outside the repository. When `xbind_typedef_required` is `true`,
declare `xbind.typedef(entry.c, entry.native)` in the XBind manifest: the
converter supports the exact-width C type, but the default table has no entry
for it. Runtime conversions can impose value restrictions; for example, Lua
raises on an unsigned result outside `lua_Integer`'s range, and borrowed C
strings do not preserve embedded NULs.

Simple aliases of mapped types inherit the mapping and name their immediate
base in `alias_of`. The adapter does not infer a layout from names such as
`UInt8`, choose a width for unbounded `Int`, assign a representation to `Char`
or opaque handles, or lower refinements, newtypes, records, variants, products,
type applications, and function signatures. It also does not emit glue or
enforce Typus semantics across the ABI.
