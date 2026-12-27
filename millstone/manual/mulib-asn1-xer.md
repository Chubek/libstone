# mulib-asn1-xer.h: ASN.1 basic XER primitive elements

## Integration

Includes mulib-schemawire.h. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

Exact plain-named XML element wrappers for signed 64-bit INTEGER, BOOLEAN nested true/false empty tags and hex OCTET STRING; overflow checks and optional ASCII whitespace in hex.

Use mulib_asn1_xer_integer_read/write, bool_read/write, octets_read/write, each with a schema-supplied plain ASCII element name. Read takes exact length, write appends to fixed-capacity cursor without a C string NUL.

## Limits

Strict restricted syntax: no namespaces/attributes/comments/DTD/entity expansion, optional XML prolog, general XER schema, alternate XER lexical spellings, arbitrary precision integer or C-XER validation.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://www.itu.int/rec/T-REC-X.693
