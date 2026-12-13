# mulib-pdfdest

Serialize explicit PDF destination arrays, without a document writer or PDF parser.
Include `mulib-pdfdest.h`; define `MULIB_IMPL_PDFDEST` and
`MULIB_IMPL_TYPECORE` in one translation unit each. Only libc and typecore are
required. The kernel is independent of other PDF kernels.

```c
mulib_pdfdest_t d = {12, MULIB_PDFDEST_XYZ, {72, 720, 1250, 0}, 7};
mulib_typecore_buf_t out = {0};
int ok = mulib_pdfdest_emit(&d, &out); /* [12 0 R /XYZ 72 720 1.250] */
mulib_typecore_free(&out);
```

`page` is an existing page object's number, 1 through 8388607; the generation
is always zero. The caller must ensure the reference is valid. `present` bit
*i* indicates `values[i]` is supplied; omitted optional values serialize as
`null`. Unused bits must be zero. Coordinates are integers in default user
space units. XYZ zoom is a nonnegative integer in thousandths; zero is PDF's
"retain current zoom" value. The supported variants and argument order are:

| Kind | Values and allowed bits |
| --- | --- |
| `MULIB_PDFDEST_XYZ` | left, top, zoom; bits 0–2 optional |
| `MULIB_PDFDEST_FIT`, `MULIB_PDFDEST_FITB` | none |
| `MULIB_PDFDEST_FITH`, `MULIB_PDFDEST_FITBH` | top; bit 0 optional |
| `MULIB_PDFDEST_FITV`, `MULIB_PDFDEST_FITBV` | left; bit 0 optional |
| `MULIB_PDFDEST_FITR` | left, bottom, right, top; all four bits required and positive area |

Returns 1 on success, 0 on invalid input or allocation failure. It appends to a
valid, initialized typecore buffer, without a terminating NUL. On failure its
contents, size and allocation are unchanged. Destination arrays can be used as
values of `/Dest`, in outlines, or in a destination name tree; this module does
not create those containers, nonzero generation references, or fractional
coordinates. PDF permits other encodings and remote destinations that are not
provided here.

From `millstone/`:

```sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfdest.c -o /tmp/pdfdest
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfdest.c -o /tmp/test-pdfdest
/tmp/test-pdfdest
```
