# mulib-pdfbox

Page rectangle geometry in C11. Include `mulib-pdfbox.h`, defining
`MULIB_IMPL_PDFBOX` in one translation unit; the header includes
`mulib-typecore.h` (define `MULIB_IMPL_TYPECORE` once if using typecore).
Link with `-lm`.

`mulib_pdfbox_t` stores lower-left `(x0,y0)` and upper-right `(x1,y1)` in
default user-space units. `mulib_pdfbox_normalize` orders arbitrary corners;
`valid` checks finite coordinates, strictly positive area and representable
width and height. `size` returns those extents; `contains` includes shared
edges; `intersect` requires positive overlap; `inset` shrinks all sides by
the same nonnegative margin. See the header for signatures.

`page` checks a deliberately strict containment policy: crop within media and
bleed, trim and art each within the effective crop. Null optional boxes default
to crop, and null crop defaults to media. This is a geometry policy, not full
PDF conformance validation: PDF consumers may intersect boxes instead, and
inheritance, rotation, UserUnit, parsing and page-tree rules are not handled.
All functions return 1 on success/true and 0 on failure/false. Outputs are
unchanged on failure; box outputs can alias inputs. Size outputs must be distinct.
Floating-point rounding applies; extreme coordinates can make an inset
indistinguishable from the original box.

From `millstone/`:

```sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfbox.c -lm -o /tmp/opencode/test-pdfbox
/tmp/opencode/test-pdfbox
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfbox.c -lm -o /tmp/opencode/example-pdfbox
/tmp/opencode/example-pdfbox
```
