# mulib-capnproto.h: Cap’n Proto unpacked wire framing and views

## Integration

Includes mulib-schemawire.h. Static inline C11/C++17; no MULIB_IMPL switch needed. All spans are borrowed, and readers/writers own no storage. Compound cursor operations leave cursor and outputs unchanged on failure; writes preflight capacity. Source bytes of a compound write must not overlap destination.

## Supported operations

Unpacked multi-segment framing and checked near struct and list pointers; primitive bit/byte/2/4/8-byte lists, inline composite struct lists and text/data views. Build near pointer words and framed prebuilt segments.

Use mulib_capnproto_message_read/write, struct_read, struct_uint, struct_pointer, list_read, list_uint, list_struct, list_text, struct_pointer_word, list_pointer_word. Caller supplies segment array up to 512; root pointer in first segment word zero; schema provides offsets.

## Limits

No far/double-far/capability pointer handling, packed transport, graph reachability/cycle validation, pointer-list traversal helpers beyond addressing words, schema defaults XOR/missing fields or allocation-based graph builder. Non-owning local views, not whole message verifier.

## Test

Run from repository root:

```sh
cc -std=c11 -Wall -Wextra -Werror -I millstone/kernels millstone/tests/test-exchange-schema-wire.c -o /tmp/schemawire-test
/tmp/schemawire-test
```

## Reference

* https://capnproto.org/encoding.html
