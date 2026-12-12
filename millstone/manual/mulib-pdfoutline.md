# mulib-pdfoutline

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFOUTLINE` (define in exactly one C translation unit)  
**Priority:** P1  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Flat outline tree serialization and bookmark registry.

## API

```c
typedef struct mulib_pdfoutline_entry { char *key; char *value; } mulib_pdfoutline_entry_t;
typedef struct mulib_pdfoutline_table { mulib_pdfoutline_entry_t *entries; size_t count, capacity; } mulib_pdfoutline_table_t;
void mulib_pdfoutline_destroy(mulib_pdfoutline_table_t *table);
int mulib_pdfoutline_set(mulib_pdfoutline_table_t *table, const char *key, const char *value);
const char *mulib_pdfoutline_get(const mulib_pdfoutline_table_t *table, const char *key);
int mulib_pdfoutline_erase(mulib_pdfoutline_table_t *table, const char *key);
```

## PDF emission

```c
int mulib_pdfoutline_root(size_t first, size_t count, mulib_typecore_buf_t *out);
int mulib_pdfoutline_item(size_t parent, size_t first, size_t count, size_t index,
                          size_t page, const char *title, mulib_typecore_buf_t *out);
```

Append a root or a single bookmark body. Assign consecutive object numbers beginning at first for the items. Index is zero-based. Parent and page are indirect object numbers. Titles are UTF-8.

Return 1 on success and 0 on failure. Output buffers retain their original bytes on failure.

## Behavior and limitations

This is a usable registry substrate, not a complete parser, formatter or standards implementation.

The public API validates arguments and most size/range boundaries; check integer and memory errors, and do not assume advanced standard conformance. For untrusted files or documents, add fuzzing and independent-format validation before production deployment.

## Integrating with MuLIB

The header includes `mulib-typecore.h`, which provides allocation-checked byte buffers and portable endian helpers. No third-party runtime library is needed for these baseline functions. Define `MULIB_IMPL_TYPECORE` once along with one implementation switch for each used module; additional translation units should include declarations only.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfoutline.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdfoutline.c -lm -o test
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
| Header | [`kernels/mulib-pdfoutline.h`](../kernels/mulib-pdfoutline.h) |
| Implementation switch | `MULIB_IMPL_PDFOUTLINE` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdfoutline.c`](../examples/mulib-pdfoutline.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdfoutline.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
