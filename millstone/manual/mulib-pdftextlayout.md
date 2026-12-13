# mulib-pdftextlayout

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFTEXTLAYOUT` (define in exactly one C translation unit)  
**Priority:** P1  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Reconstruct positioned PDF text runs as rows of monospace text while preserving
horizontal layout with leading spaces.

## API

```c
typedef struct mulib_pdftextlayout_span
{
  double x, y;
  const char *text;
} mulib_pdftextlayout_span_t;
int mulib_pdftextlayout_monospace(const mulib_pdftextlayout_span_t *spans,
                                  size_t count, double advance,
                                  double row_tolerance, size_t max_columns,
                                  mulib_typecore_buf_t *out);
```

`x` and `y` are page-space points with a bottom-left origin. Spans whose
baselines differ by no more than `row_tolerance` are treated as one row. Rows are
emitted top to bottom, and spans inside a row are ordered left to right. A span
at `x` starts at column `round(x / advance)`, so gaps become spaces. Text is
validated as UTF-8 and control characters are rejected. One code point advances
one column.

`max_columns` rejects a span whose computed column exceeds the limit. Pass zero
for no caller-imposed limit; a defensive limit of one million columns and a
64 MiB output cap still apply. Output is appended to `out` and is unchanged on
failure.

## Behavior and limitations

This helper rebuilds a readable monospace approximation from already extracted
text runs. It does not parse content streams, map fonts to glyph widths,
recognize columns or tables, or reverse the text matrix. Proportional fonts
need an external extractor that emits positioned runs.

## Integrating with MuLIB

The header includes `mulib-typecore.h` for UTF-8 decoding and allocation-checked
buffers. Define `MULIB_IMPL_TYPECORE` once along with
`MULIB_IMPL_PDFTEXTLAYOUT`.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdftextlayout.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdftextlayout.c -lm -o test
./test
```

## Hardening checklist

- Add boundary, allocation-failure, overflow and malformed-input tests.
- Compare against a mature text extraction implementation when one is available.
- Preserve caller-owned vs callee-owned resources in documentation.
- Support deterministic results and failure-atomic writes on all APIs.
- Add integration fixtures for multi-column and multi-page documents.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-pdftextlayout.h`](../kernels/mulib-pdftextlayout.h) |
| Implementation switch | `MULIB_IMPL_PDFTEXTLAYOUT` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdftextlayout.c`](../examples/mulib-pdftextlayout.c) |

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdftextlayout.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
