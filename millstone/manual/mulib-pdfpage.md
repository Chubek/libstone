# mulib-pdfpage

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFPAGE` (define in exactly one C translation unit)  
**Priority:** P1  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Page selection, split ranges and merge destinations for PDF assembly.

## API

```c
typedef struct mulib_pdfpage_range { size_t first, count; } mulib_pdfpage_range_t;
int mulib_pdfpage_parse(const char *spec, size_t page_count, size_t *pages,
                        size_t capacity, size_t *count);
int mulib_pdfpage_split(size_t page_count, size_t chunk,
                        mulib_pdfpage_range_t *ranges, size_t capacity,
                        size_t *count);
int mulib_pdfpage_merge(const size_t *counts, size_t documents, size_t *starts,
                        size_t *total);
int mulib_pdfpage_range_label(const mulib_pdfpage_range_t *range, char *buffer,
                              size_t capacity);
```

`mulib_pdfpage_parse` accepts a 1-based selection such as `1-3,5,8-`. A trailing
`-` selects through the last page; `-3` selects pages 1 through 3. Output indexes
are zero-based and follow the order written in the specification, so duplicate
pages are preserved. The output array is unchanged when the selection does not
fit `capacity`.

`mulib_pdfpage_split` divides `page_count` pages into consecutive ranges of at
most `chunk` pages. `mulib_pdfpage_merge` maps per-document page counts to
destination start pages using zero-based indexing. `mulib_pdfpage_range_label`
formats a range as a 1-based `first-last` string suitable for a filename.

Return 1 on success and 0 on failure.

## Behavior and limitations

The parser is intentionally small: it does not read a PDF file, resolve named
destinations, or inspect page labels. It validates numeric bounds, overflow,
empty selections and malformed separators. `page_count` and the capacity are
limited to ten million entries to bound work.

## Integrating with MuLIB

The header includes `mulib-typecore.h` for the common C11 substrate. No
third-party runtime library is needed. Define `MULIB_IMPL_TYPECORE` once along
with `MULIB_IMPL_PDFPAGE`; additional translation units should include
declarations only.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfpage.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdfpage.c -lm -o test
./test
```

## Hardening checklist

- Add boundary, allocation-failure, overflow and malformed-input tests.
- Compare against a mature PDF page-selection implementation when one is available.
- Preserve caller-owned vs callee-owned resources in documentation.
- Support deterministic results and failure-atomic writes on all APIs.
- Add integration fixtures for merge and split workflows.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-pdfpage.h`](../kernels/mulib-pdfpage.h) |
| Implementation switch | `MULIB_IMPL_PDFPAGE` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdfpage.c`](../examples/mulib-pdfpage.c) |

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdfpage.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
