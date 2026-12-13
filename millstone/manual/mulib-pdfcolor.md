# mulib-pdfcolor

`mulib-pdfcolor` emits PDF content-stream device color operators. Include
`mulib-pdfcolor.h`; define `MULIB_IMPL_TYPECORE` and `MULIB_IMPL_PDFCOLOR`
in exactly one translation unit. Other translation units include declarations
without those switches. The implementation uses C11 and `mulib-typecore.h`.

```c
int mulib_pdfcolor_emit(mulib_typecore_buf_t *out,
                        mulib_pdfcolor_space_t space,
                        mulib_pdfcolor_target_t target,
                        const double *components, size_t count);
```

Select `MULIB_PDFCOLOR_GRAY`, `MULIB_PDFCOLOR_RGB`, or
`MULIB_PDFCOLOR_CMYK`, with exactly 1, 3, or 4 components respectively.
`MULIB_PDFCOLOR_FILL` emits `g`, `rg`, or `k`;
`MULIB_PDFCOLOR_STROKE` emits `G`, `RG`, or `K`. Each operation ends in a
newline. Components must be finite and in the inclusive range [0, 1]; invalid
values are rejected rather than clipped.

The function returns 1 on success, 0 on invalid input or allocation failure.
It appends to a valid caller-owned typecore buffer, which is not NUL-terminated
by this function. On failure its metadata and existing contents are unchanged.
Release dynamically allocated storage with `mulib_typecore_free`.

Operands are rounded to six decimal places and trailing zeroes are removed.
The formatting is locale-independent and never uses exponent notation; values
closer than half a millionth to an endpoint may round to that endpoint.
This is not a color conversion or color management API. It does not emit
named color spaces, ICC profiles, spot colors, patterns, transparency, PDF
objects, streams, or complete PDF documents. The caller must embed these bytes
in a suitable content stream and manage graphics state.

From `millstone/`:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfcolor.c -o /tmp/test-pdfcolor
/tmp/test-pdfcolor
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfcolor.c -o /tmp/example-pdfcolor
/tmp/example-pdfcolor
```
