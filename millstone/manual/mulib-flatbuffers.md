# flatbuffers

[Manuals](README.md) · [Library index](index.md)

Borrowed checked table views and scalar-only root-table writer, not a FlatBuffers schema compiler.
`root` opens a non-size-prefixed LE32 root offset; `table` validates the signed
vtable distance, vtable/object lengths and bounds (including shared forward
vtables), rejecting overlapping vtable/object ranges. `uint` reads a present field of width 1..8; `string` follows a forward
offset, checking length and NUL termination. Returns 1 valid/found, 0 malformed,
absent or invalid; outputs unchanged on failure. Input must remain immutable.
Field access also checks the view's full ranges before adding offsets. String
offsets must skip their complete four-byte offset field.

No schema/default interpretation, union interpretation, UTF-8 checking or
whole-buffer verification. Additive nested-table, fixed-width vector and
scalar-only builder APIs are described below. Caller chooses correct scalar width.
Do not treat local field checks as validation of every reachable object.
Switches: `MULIB_IMPL_FLATBUFFERS`, `MULIB_IMPL_BYCUTILS`, `MULIB_IMPL_BINFILE`.
Example: `examples/modules/flatbuffers.c`.

<!-- manual-interface -->
## Public header reference

Verbatim declaration section from [`kernels/mulib-flatbuffers.h`](../kernels/mulib-flatbuffers.h).
Include the header in application code; dependency types come from its includes.

<details>
<summary>Types, constants, and declarations</summary>

```c
/** @file mulib-flatbuffers.h
 * @brief Bounds-checked FlatBuffers table/scalar/string/vector views and scalar
 * root table building, not a schema
 * compiler. Define MULIB_IMPL_FLATBUFFERS and MULIB_IMPL_BYCUTILS once.
 * Borrowed, immutable bytes. */
#ifndef MULIB_FLATBUFFERS_H
#define MULIB_FLATBUFFERS_H
#include "mulib-binfile.h"
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
extern "C"
{
#endif
  typedef struct mulib_flatbuffers_table
  {
    mulib_binfile_t file;
    size_t table, vtable, object_size, vtable_size;
  } mulib_flatbuffers_table_t;
  /** @brief Open table at byte offset; signed vtable offsets may be
   * forward/backward. 1 success, 0 malformed/invalid. No whole-schema
   * verification is claimed. */
  int mulib_flatbuffers_table (const void *data, size_t size, size_t offset,
                               mulib_flatbuffers_table_t *out);
  /** @brief Open root from LE32 root offset; size-prefixed buffers not
   * supported. */
  int mulib_flatbuffers_root (const void *data, size_t size,
                              mulib_flatbuffers_table_t *out);
  /** @brief Scalar field id, width 1..8; 1 found, 0 absent/invalid. */
  int mulib_flatbuffers_uint (const mulib_flatbuffers_table_t *table,
                              unsigned field, unsigned width, uint64_t *out);
  /** @brief String field, checking forward offset, length and terminator. 1
   * found, 0 absent/malformed. UTF-8 is not checked; returned length excludes
   * terminator. */
  int mulib_flatbuffers_string (const mulib_flatbuffers_table_t *table,
                                unsigned field, mulib_binfile_t *out);
  /** Open an optionally size-prefixed root and check optional 4-byte ID.
   * For size-prefix mode the declared length must equal size minus four. */
  int mulib_flatbuffers_root_ex (const void *, size_t, int size_prefix,
                                 const unsigned char identifier[4],
                                 mulib_flatbuffers_table_t *);
  /** Resolve nested table field. */
  int mulib_flatbuffers_child (const mulib_flatbuffers_table_t *, unsigned,
                               mulib_flatbuffers_table_t *);
  /** Borrow fixed-width scalar/vector bytes. Element alignment and
   * element semantic domains remain schema-dependent. */
  int mulib_flatbuffers_vector (const mulib_flatbuffers_table_t *, unsigned,
                                size_t element_width, mulib_binfile_t *, size_t *);
  /** Build a single scalar-only root table (widths 1,2,4,8).
   * Field IDs strictly increasing; missing slots use schema defaults.
   * No references/pointers.
   * Optional identifier is exactly four bytes. Caller owns output bytes.
   * No overlapping fields input or identifier with writable destination. */
  typedef struct mulib_flatbuffers_scalar_field
  {
    unsigned id, width;
    uint64_t value;
  } mulib_flatbuffers_scalar_field_t;
  int mulib_flatbuffers_build_scalars (void *, size_t,
      const unsigned char identifier[4], const mulib_flatbuffers_scalar_field_t *,
      size_t field_count, size_t *written);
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
| Header | [`kernels/mulib-flatbuffers.h`](../kernels/mulib-flatbuffers.h) |
| Implementation switch | `MULIB_IMPL_FLATBUFFERS` |
| Repository-local includes | [mulib-binfile](mulib-binfile.md), [mulib-bycutils](mulib-bycutils.md) |
| Complete example | [`examples/modules/flatbuffers.c`](../examples/modules/flatbuffers.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/flatbuffers.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->


## Additional table APIs

`mulib_flatbuffers_root_ex` verifies an optional four-byte file identifier
and can consume a size-prefixed buffer (prefix must exactly equal the
remaining input length). `mulib_flatbuffers_child` follows a nested table
uoffset and `mulib_flatbuffers_vector` returns the borrowed fixed-width vector
payload and element count after checking multiplication and bounds.

`mulib_flatbuffers_build_scalars` builds a root table consisting only of
scalar fields supplied in strictly increasing field ID order. Width may be
1, 2, 4 or 8, bits must fit that width, and optional identifier is four bytes.
Missing slots remain zero in the vtable (generated reader uses its own
schema defaults). The builder does not create referenced strings, vectors,
unions or nested records. No full schema verification is claimed.

See https://flatbuffers.dev/internals/ and the test in
`millstone/tests/test-exchange-schema-wire.c`.
