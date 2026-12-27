# mulib-cdr.h: DDS Plain CDR / XCDR1

## Integration

Includes mulib-schemawire.h. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

RTPS encapsulation IDs CDR_BE/CDR_LE, zero-options only. Natural 1/2/4/8-byte alignment relative to body; signed/unsigned values, boolean, raw IEEE bits via unsigned and length-prefixed octets/narrow strings.

Use mulib_cdr_begin(output,capacity,big,&writer) and mulib_cdr_encoded_size or mulib_cdr_open(input,size,&reader). Then mulib_cdr_uint_read/write, int_read/write, bool_read/write, bytes_read/write(string or octet sequence); width 4/8 for floating bits.

## Limits

No parameter-list CDR, XCDR2, wchar/wstring, automatic type schema, host-native string encoding conversion or transport handling. Input padding bytes are ignored, output padding is zero; nonzero encapsulation options rejected.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://www.omg.org/spec/DDS-XTypes/1.3/PDF
