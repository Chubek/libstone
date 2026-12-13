# mulib-pdfmatrix

PDF affine geometry in C11. Include `mulib-pdfmatrix.h`, defining
`MULIB_IMPL_PDFMATRIX` in one translation unit; the header includes
`mulib-typecore.h` (define `MULIB_IMPL_TYPECORE` once if using typecore).
Link with `-lm`.

`mulib_pdfmatrix_t` stores `a,b,c,d,e,f`, mapping `(x,y)` to
`(a*x+c*y+e, b*x+d*y+f)`. The identity, translate, scale and rotate
constructors write matrices; rotation is counterclockwise in radians.
`mulib_pdfmatrix_multiply(left,right,out)` applies `right` first and
then `left`. `mulib_pdfmatrix_inverse` inverts a nonsingular matrix;
`mulib_pdfmatrix_point` transforms a point. See the header for signatures.
Output matrices may alias inputs; point output pointers must be distinct.
Functions return 1 on success, 0 on failure; outputs are unchanged on failure.

Inputs and results must be finite. Arithmetic uses `long double` intermediates
and rejects nonfinite intermediates, singular determinants and results outside
the range of `double`; behavior near singularity is subject to floating-point
rounding and platform precision. Underflow may round to zero. This is geometry,
not a PDF parser, serializer, graphics-state manager, or clipping engine.

From `millstone/`:

```sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfmatrix.c -lm -o /tmp/opencode/test-pdfmatrix
/tmp/opencode/test-pdfmatrix
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfmatrix.c -lm -o /tmp/opencode/example-pdfmatrix
/tmp/opencode/example-pdfmatrix
```
