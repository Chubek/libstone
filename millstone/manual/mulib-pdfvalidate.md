# mulib-pdfvalidate

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFVALIDATE` (define in exactly one C translation unit)  
**Priority:** P1  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Bounded structural preflight for PDF files: header, end marker, cross-reference
pointer, xref table or stream, trailer and root object.

## API

```c
typedef struct mulib_pdfvalidate_report
{
  unsigned major, minor;
  size_t objects;
  int header, eof, startxref, xref_table, xref_stream, trailer, root, valid;
} mulib_pdfvalidate_report_t;
int mulib_pdfvalidate_header(mulib_typecore_slice_t file, unsigned *major,
                             unsigned *minor);
int mulib_pdfvalidate_scan(mulib_typecore_slice_t file,
                           mulib_pdfvalidate_report_t *report);
```

`mulib_pdfvalidate_header` finds a `%PDF-M.N` header within the first 1024
bytes, allowing a short leading preamble.

`mulib_pdfvalidate_scan` always fills the report and returns 1 only when every
required marker is present. It searches the final 4096 bytes for `%%EOF` and
`startxref`, follows the trailing cross-reference offset, and accepts either a
classic `xref` table or an `/Type /XRef` stream. A classic table requires a
`trailer`; an xref stream satisfies the trailer role. `/Root` must appear after
the cross-reference offset.

`objects` counts `" obj"` markers and is approximate. It is not an
xref-derived object count.

## Behavior and limitations

This is a fast preflight, not a PDF/A validator or a parser. It does not verify
xref entry offsets, object numbers, stream lengths, encryption, page trees,
fonts, colour spaces, tagged structure, metadata or conformance levels. Treat a
successful scan as permission to attempt real parsing, not as proof of
correctness.

## Integrating with MuLIB

The header includes `mulib-typecore.h` for the slice type. Define
`MULIB_IMPL_TYPECORE` once along with `MULIB_IMPL_PDFVALIDATE`.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfvalidate.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdfvalidate.c -lm -o test
./test
```

## Hardening checklist

- Add boundary, allocation-failure, overflow and malformed-input tests.
- Compare against a mature PDF parser and validator.
- Preserve caller-owned vs callee-owned resources in documentation.
- Support deterministic results and failure-atomic writes on all APIs.
- Add integration fixtures for classic xref, xref streams and incremental updates.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-pdfvalidate.h`](../kernels/mulib-pdfvalidate.h) |
| Implementation switch | `MULIB_IMPL_PDFVALIDATE` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdfvalidate.c`](../examples/mulib-pdfvalidate.c) |

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdfvalidate.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
