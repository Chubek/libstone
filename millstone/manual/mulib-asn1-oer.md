# mulib-asn1-oer.h: ASN.1 OER/COER primitives

## Integration

Includes mulib-schemawire.h. Includes mulib-ber.h for signed integer width helper. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

Minimal definite length determinants, length-prefixed octets, unconstrained signed integers up to 64 bits (minimal two's complement), canonical BOOLEAN 00/FF.

Use mulib_asn1_oer_length_read/write, bytes_read/write, integer_read/write, bool_read/write. Fixed-width schema-selected integer fields use schemawire endian primitives.

## Limits

A strict COER-compatible primitive subset, not general OER acceptance, schema resolution or complete canonical encoding.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://www.itu.int/rec/T-REC-X.696
