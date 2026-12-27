# mulib-asn1-per.h: ASN.1 unaligned PER primitives

## Integration

Includes mulib-schemawire.h. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

MSB-first bit cursor, finite constrained whole-number lower-bound-relative offset up to 64 bits, nonfragmented unconstrained length determinants 0..16383.

Use mulib_asn1_per_bits_read/write, mulib_asn1_per_constrained_read/write(span=max-min,offset=value-min), mulib_asn1_per_length_read/write. Cursor lengths are bits, not bytes. Initialize unused output tail bits to zero for a zero-padded complete encoding.

## Limits

No automatic optional/extension fields, sequencing/open types/fragmented lengths, aligned PER, complete PER or canonical PER schema processing.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://www.itu.int/rec/T-REC-X.691
