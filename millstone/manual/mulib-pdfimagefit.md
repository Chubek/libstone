# mulib-pdfimagefit

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFIMAGEFIT` (define in exactly one C translation unit)  
**Priority:** P1  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Compute image placement rectangles on a PDF page, emit the corresponding
content-stream operation, and calculate raster dimensions for PDF-to-image
export.

## API

```c
enum
{
  MULIB_PDFIMAGEFIT_CONTAIN = 0,
  MULIB_PDFIMAGEFIT_COVER = 1,
  MULIB_PDFIMAGEFIT_STRETCH = 2
};
typedef struct mulib_pdfimagefit_box
{
  double x, y, width, height;
} mulib_pdfimagefit_box_t;
int mulib_pdfimagefit_page(double page_width, double page_height,
                           double margin, double image_width,
                           double image_height, int mode,
                           mulib_pdfimagefit_box_t *out);
int mulib_pdfimagefit_placement(const mulib_pdfimagefit_box_t *box,
                                unsigned resource, mulib_typecore_buf_t *out);
int mulib_pdfimagefit_raster(double page_width, double page_height,
                             unsigned dpi, size_t *pixel_width,
                             size_t *pixel_height);
```

`mulib_pdfimagefit_page` insets the page by `margin` on every side. `CONTAIN`
preserves the image aspect ratio and fits it inside the inset box. `COVER`
preserves the aspect ratio and covers the box, which may extend beyond the
margins. `STRETCH` fills the inset box exactly. All three center the result.

`mulib_pdfimagefit_placement` appends
`q width 0 0 height x y cm /ImN Do Q` for a positive image resource number.

`mulib_pdfimagefit_raster` computes `ceil(points * dpi / 72)` for each page
dimension. DPI is limited to 1 through 2400 and each result is capped at one
million pixels.

Return 1 on success and 0 on failure. Output buffers are unchanged on failure.

## Behavior and limitations

The geometry helper does not decode image formats, read EXIF orientation,
rotate pages, account for crop boxes or transparency groups, or perform actual
rasterization. It only computes page-space rectangles and pixel extents. The
caller remains responsible for adding the image XObject and its resource name.

## Integrating with MuLIB

The header includes `mulib-typecore.h` and shares the internal
`detail/mulib-pdfemit.h` formatting helpers with the other PDF kernels. Define
`MULIB_IMPL_TYPECORE` once along with `MULIB_IMPL_PDFIMAGEFIT`.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfimagefit.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdfimagefit.c -lm -o test
./test
```

## Hardening checklist

- Add boundary, allocation-failure, overflow and malformed-input tests.
- Compare geometry with a mature image-to-PDF converter.
- Preserve caller-owned vs callee-owned resources in documentation.
- Support deterministic results and failure-atomic writes on all APIs.
- Add integration fixtures for A4, Letter, landscape and cropped pages.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-pdfimagefit.h`](../kernels/mulib-pdfimagefit.h) |
| Implementation switch | `MULIB_IMPL_PDFIMAGEFIT` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdfimagefit.c`](../examples/mulib-pdfimagefit.c) |

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdfimagefit.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
