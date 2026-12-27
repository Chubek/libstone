# mulib-avro.h: Avro binary value primitives

## Integration

Includes mulib-schemawire.h. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

ZigZag long/int, boolean, IEEE float bits, bytes/UTF-8 string, union/enum index, array/map block headers including negative count and byte-size.

Use mulib_avro_read/write_long, read/write_int, read/write_bool, read/write_float_bits, read/write_bytes, read/write_index, read/write_block. Fixed fields use schemawire take/put. Null consumes no bytes. Records concatenate their ordered fields.

## Limits

No automatic schema parsing, reader/writer schema resolution, object container files (separate transport), or automatic map uniqueness checks. Schema specifies ordering, item type, union branch, and caller verifies negative-size blocks consume exactly size bytes.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://avro.apache.org/docs/1.12.0/specification/
