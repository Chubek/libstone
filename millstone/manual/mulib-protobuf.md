# Protobuf wire fields

[Manuals](README.md) · [Library index](index.md)

Define `MULIB_IMPL_PROTOBUF`, `VARINT` and `BUFFER`. Wire types 0,1,2,5 are
supported by the legacy read/write API; the additive scanner below also recognizes matching groups. No generated schema semantics. Bytes views borrow input.
Read returns 1 success, 0 truncation, -1 invalid, leaving outputs unchanged on
failure. Write atomically appends. ZigZag handles the full int64 range.
[Example](../examples/modules/protobuf.c), [contracts](storage-server.md).

<!-- manual-interface -->
## Public header reference

Verbatim declaration section from [`kernels/mulib-protobuf.h`](../kernels/mulib-protobuf.h).
Include the header in application code; dependency types come from its includes.

<details>
<summary>Types, constants, and declarations</summary>

```c
/** @file mulib-protobuf.h
 * @brief Schema-free Protobuf wire fields (varint/fixed64/bytes/fixed32).
 * Define MULIB_IMPL_PROTOBUF, VARINT and BUFFER. Legacy read/write omit groups;
 * the bounded next/write_group API handles matching groups.
 * Read: 1 field, 0 truncated, -1 invalid. Failure unchanged. Write: 1/0,
 * failure-atomic append. No generated messages or implicit signed conversion.
 */
#ifndef MULIB_PROTOBUF_H
#define MULIB_PROTOBUF_H
#include "mulib-buffer.h"
#include "mulib-varint.h"
#include "mulib-schemawire.h"
#ifdef __cplusplus
extern "C"
{
#endif
  typedef struct mulib_protobuf_field
  {
    uint32_t number;
    unsigned wire;
    uint64_t value;
    const unsigned char *data;
    size_t length;
  } mulib_protobuf_field_t;
  int mulib_protobuf_read (const void *data, size_t length,
                           mulib_protobuf_field_t *out, size_t *consumed);
  int mulib_protobuf_write (mulib_buffer_t *out,
                            const mulib_protobuf_field_t *field);
  uint64_t mulib_protobuf_zigzag (int64_t value);
  int64_t mulib_protobuf_unzigzag (uint64_t value);
  /** Borrow whole encoded field, including legacy matching group tags.
   * Cursor and item budget unchanged on failure. max_depth <= 64.
   * Return 1 field, 0 exact end, -1 malformed/truncated/exhausted budget. */
  typedef struct mulib_protobuf_item
  {
    mulib_protobuf_field_t field;
    mulib_schemawire_span_t encoded;
  } mulib_protobuf_item_t;
  int mulib_protobuf_next (mulib_schemawire_reader_t *, unsigned max_depth,
                           size_t *field_budget, mulib_protobuf_item_t *);
  /** Read an individual packed scalar in wire type 0, 1 or 5. */
  int mulib_protobuf_packed_next (mulib_schemawire_reader_t *, unsigned wire,
                                  uint64_t *);
  /** Append group with already encoded/validated matching body. */
  int mulib_protobuf_write_group (mulib_buffer_t *, uint32_t,
                                  const void *, size_t, size_t field_budget);

#ifdef __cplusplus
}
#endif
#endif
```

</details>
<!-- /manual-interface -->

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-protobuf.h`](../kernels/mulib-protobuf.h) |
| Implementation switch | `MULIB_IMPL_PROTOBUF` |
| Repository-local includes | [mulib-buffer](mulib-buffer.md), [mulib-schemawire](mulib-schemawire.md), [mulib-varint](mulib-varint.md) |
| Complete example | [`examples/modules/protobuf.c`](../examples/modules/protobuf.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/protobuf.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->


## Group-aware scanning and packed scalars

The original field reader/writer retains its behavior and rejects legacy group
wire types. The additive `mulib_protobuf_next` API scans a borrowed schemawire
reader, returns complete encoded spans, and accepts properly matched groups
within a maximum depth (<=64) and field budget. Group payload excludes the
end tag, encoded span includes both tags. `mulib_protobuf_write_group` checks
the body and appends start/body/end atomically. `mulib_protobuf_packed_next`
iterates packed wire types 0, 1 or 5; it does not infer a scalar schema.
Noncanonical varints remain accepted as in the original API. These tools do
not check schema-defined enum membership, ranges, or UTF-8 semantics.

See https://protobuf.dev/programming-guides/encoding/ and the test in
`millstone/tests/test-exchange-schema-wire.c`.
