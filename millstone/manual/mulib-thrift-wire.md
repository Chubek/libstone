# mulib-thrift-wire.h: Thrift Binary and Compact protocols

## Integration

Includes mulib-schemawire.h. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

Strict versioned RPC headers, Binary field/container headers/byte strings and bounded recursive unknown-field skipping; Compact field-ID deltas, explicit IDs, list/map headers, byte strings and versioned message headers.

Use mulib_thrift_binary_message_read/write and binary_field_read/write, binary_collection_read/write, binary_bytes_read/write, binary_skip. Compact counterparts use mulib_thrift_compact_* and compact wire type nibbles (bool in field header); signed compact values use schemawire ZigZag, binary signed values use big endian, compact double uses little endian.

## Limits

No transport, service dispatch, schema-generated bindings, compact recursive skipping, or non-strict legacy RPC header acceptance. Caller tracks previous field ID per struct and bool payload values.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://github.com/apache/thrift/blob/master/doc/specs/thrift-binary-protocol.md
* https://github.com/apache/thrift/blob/master/doc/specs/thrift-compact-protocol.md
