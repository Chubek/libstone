# mulib-ber.h: ASN.1 BER/DER/CER TLV framing

## Integration

Includes mulib-schemawire.h. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

Low/high tag number, short/long lengths, bounded constructed traversal, BER/CER indefinite framing with matched EOC, DER definite/minimal framing, selected canonical universal BOOLEAN/INTEGER/NULL/BIT STRING checks. Minimal definite TLV and signed INTEGER writers.

Use mulib_ber_read(reader,mode,max_depth,&budget,&value) with modes MULIB_BER, MULIB_BER_DER, MULIB_BER_CER, a positive depth <=64, and positive TLV budget. Use mulib_ber_write for tag/class/contents or mulib_ber_write_integer.

## Limits

Not a complete X.690 semantic validator: SET/SET OF ordering, time/string/OID constraints, CER fragment-size and concatenation rules, tagging and ASN.1 type constraints are schema-dependent/unimplemented. CER verifies constructed indefinite framing and rejects supported primitive universal strings longer than 1000 bytes; writer does not automatically segment them. High-tag numbers bounded to uint64_t and lengths to size_t.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://www.itu.int/rec/T-REC-X.690
