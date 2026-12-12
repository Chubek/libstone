# mulib-pdfstructure

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFSTRUCTURE` (define in exactly one C translation unit)  
**Priority:** P2  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

PDF 1.4 object assembly, stream serialization and structure registry.

## API

```c
typedef struct mulib_pdfstructure_entry { char *key; char *value; } mulib_pdfstructure_entry_t;
typedef struct mulib_pdfstructure_table { mulib_pdfstructure_entry_t *entries; size_t count, capacity; } mulib_pdfstructure_table_t;
void mulib_pdfstructure_destroy(mulib_pdfstructure_table_t *table);
int mulib_pdfstructure_set(mulib_pdfstructure_table_t *table, const char *key, const char *value);
const char *mulib_pdfstructure_get(const mulib_pdfstructure_table_t *table, const char *key);
int mulib_pdfstructure_erase(mulib_pdfstructure_table_t *table, const char *key);
```

## PDF emission

```c
int mulib_pdfstructure_stream(mulib_typecore_slice_t data, mulib_typecore_buf_t *out);
int mulib_pdfstructure_write(const mulib_typecore_slice_t *objects, size_t count,
                             size_t root, size_t info, mulib_typecore_buf_t *out);
```

Supply trusted object bodies in ID order starting at 1. Include the catalog and page tree. Pass 0 for absent Info. The writer requires an empty destination and generates generation-zero classic xref entries. It does not validate object syntax or references inside bodies. Stream takes raw bytes and emits an unfiltered stream body.

Return 1 on success and 0 on failure. Output buffers retain their original bytes on failure.

## Behavior and limitations

This is a usable registry substrate, not a complete parser, formatter or standards implementation.

The public API validates arguments and most size/range boundaries; check integer and memory errors, and do not assume advanced standard conformance. For untrusted files or documents, add fuzzing and independent-format validation before production deployment.

## Integrating with MuLIB

The header includes `mulib-typecore.h`, which provides allocation-checked byte buffers and portable endian helpers. No third-party runtime library is needed for these baseline functions. Define `MULIB_IMPL_TYPECORE` once along with one implementation switch for each used module; additional translation units should include declarations only.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfstructure.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdfstructure.c -lm -o test
./test
```

## Hardening checklist

- Add boundary, allocation-failure, overflow and malformed-input tests.
- Compare with a mature reference implementation whenever the domain has a normative file format or algorithm.
- Preserve caller-owned vs callee-owned resources in documentation.
- Support deterministic results and failure-atomic writes on all APIs.
- Add integration fixtures for every dependent format and target.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-pdfstructure.h`](../kernels/mulib-pdfstructure.h) |
| Implementation switch | `MULIB_IMPL_PDFSTRUCTURE` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdfstructure.c`](../examples/mulib-pdfstructure.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdfstructure.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->

## Combined example

From millstone run `make build/test-pdf-emit` and then
`build/test-pdf-emit example.pdf`. The [integration test](../tests/test-pdf-emit.c)
assembles eleven objects, including a binary image, a note, two bookmarks
and a Unicode title. It checks the offsets against the serialized object IDs.
Object numbers correspond to array indices plus one. Keep all borrowed slices
alive until the writer returns. Free each owned buffer with `mulib_typecore_free`.
