# mulib-etch.h: Apache Etch binary protocol v3

## Integration

Includes mulib-schemawire.h. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

Tiny integers, signed 8/16/32/64-bit packed tagged integers, float/double bit scalars, boolean/null/NONE, UTF8 string and bytes, hashed structure header and TCP magic/length frame.

Use mulib_etch_int_read/write, bytes_read/write, scalar_read/write, frame_read/write, struct_read/write. Version/type/hash and count are checked. Schema-selected fields supply signed int32 hash keys and end with NONE.

## Limits

No string-name negotiation, hash derivation, automatic array/custom traversal, complete message validation or service/transport dispatch. Array/custom value tags rejected by scalar reader; nested CUSTOM header can be explicitly parsed via struct API.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://etch.apache.org/documentation/etch-binary-protocol.html
* https://github.com/apache/etch/blob/master/binding-java/runtime/src/main/java/org/apache/etch/bindings/java/transport/fmt/binary/BinaryTaggedDataOutput.java
