# mulib-sbe.h: FIX SBE conventional wire composites

## Integration

Includes mulib-schemawire.h. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

Standard four-uint16 message header, two-uint16 repeating group dimensions, length-prefixed variable data (1/2/4-byte length), schema-offset fixed scalar fields. Explicit endian.

Use mulib_sbe_header_read/write, group_read/write, fixed_read, vardata_read/write. After reading header use block_length to bound fixed block; use acting version and template ID to choose schema, caller handles group bodies and variable data.

## Limits

SBE schemas may customize headers/dimensions; this header handles only specified conventional composites. No XML schema compiler, automatic version evolution, generated message codecs, framing or nullable sentinel policy.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://www.fixtrading.org/standards/sbe/
