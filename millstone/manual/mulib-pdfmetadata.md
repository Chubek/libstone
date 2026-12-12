# mulib-pdfmetadata

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFMETADATA` (define in exactly one C translation unit)  
**Priority:** P1  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Document Info dictionary emission and metadata registry.

## API

```c
typedef struct mulib_pdfmetadata_entry { char *key; char *value; } mulib_pdfmetadata_entry_t;
typedef struct mulib_pdfmetadata_table { mulib_pdfmetadata_entry_t *entries; size_t count, capacity; } mulib_pdfmetadata_table_t;
void mulib_pdfmetadata_destroy(mulib_pdfmetadata_table_t *table);
int mulib_pdfmetadata_set(mulib_pdfmetadata_table_t *table, const char *key, const char *value);
const char *mulib_pdfmetadata_get(const mulib_pdfmetadata_table_t *table, const char *key);
int mulib_pdfmetadata_erase(mulib_pdfmetadata_table_t *table, const char *key);
```

## PDF emission

```c
int mulib_pdfmetadata_info(const mulib_pdfmetadata_table_t *t, mulib_typecore_buf_t *out);
```

Serialize UTF-8 Title, Author, Subject, Keywords, Creator and Producer values into Unicode PDF strings. Other keys fail to prevent silent loss.

Return 1 on success and 0 on failure. Output buffers retain their original bytes on failure.

## Behavior and limitations

This is a usable registry substrate, not a complete parser, formatter or standards implementation.

The public API validates arguments and most size/range boundaries; check integer and memory errors, and do not assume advanced standard conformance. For untrusted files or documents, add fuzzing and independent-format validation before production deployment.

## Integrating with MuLIB

The header includes `mulib-typecore.h`, which provides allocation-checked byte buffers and portable endian helpers. No third-party runtime library is needed for these baseline functions. Define `MULIB_IMPL_TYPECORE` once along with one implementation switch for each used module; additional translation units should include declarations only.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfmetadata.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdfmetadata.c -lm -o test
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
| Header | [`kernels/mulib-pdfmetadata.h`](../kernels/mulib-pdfmetadata.h) |
| Implementation switch | `MULIB_IMPL_PDFMETADATA` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdfmetadata.c`](../examples/mulib-pdfmetadata.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdfmetadata.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
