# mulib-bond.h: Bond Compact Binary protocol v1/v2

## Integration

Includes mulib-schemawire.h. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

Optional marshaled protocol/version header, compact field IDs with 0/1/2-byte extensions, v1/v2 list/map count formats, bounded signed and unsigned numeric primitives, string/wstring code-unit lengths, and v2 struct block length.

Use mulib_bond_header_read/write, field_read/write, collection_read/write, uint_read/write, int_read/write, string_read/write, v2_struct_read/write. Raw float/double bits with schemawire fixed little endian; bool represented by validated byte 0/1.

## Limits

No Bond Fast/Simple Binary codecs or generated bindings, automatic defaults, schema metadata or inheritance semantics, UTF-16 surrogate validation, automatic recursive unknown-type skipping. v2 struct span checks length/last STOP but caller validates fields/structure.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://github.com/microsoft/bond/blob/master/cpp/inc/bond/protocol/compact_binary.h
