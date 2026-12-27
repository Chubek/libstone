# mulib-schemawire.h: Allocation-free schema wire primitives

## Integration

None. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

Reader/writer cursors, borrowed spans, transactional fixed-width little/big endian unsigned/signed values, canonical optional ULEB128, ZigZag and UTF-8 checking.

Use mulib_schemawire_reader_t and mulib_schemawire_writer_t with offset initially 0; call mulib_schemawire_uint_read/write, mulib_schemawire_sint_read/write, mulib_schemawire_var_read/write, mulib_schemawire_zig_read/write, or mulib_schemawire_take/put.

## Limits

No allocations or transport; spans borrow input. Multi-part writes require input buffers not overlap prefixes/output, and all caller-supplied spans must actually name the stated memory.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

The shared cursor, fixed-width, ULEB128 and ZigZag operations delegate to [DataWire](data-exchange-core.md). The SchemaWire public cursor types and Boolean return convention are retained; no implementation switch is required.
