# mulib-pdflabels

Formats a page label from caller-supplied PDF-style label ranges. This is a
small formatting kernel, not a PDF parser or writer.

## API

Include `mulib-pdflabels.h`. Define `MULIB_IMPL_PDFLABELS` and
`MULIB_IMPL_TYPECORE` in one C11 translation unit.

`mulib_pdflabels_format(ranges, count, page_count, page, buffer, capacity)`
returns 1 on success, 0 on failure. `page` and range `first` values are
zero-based. Ranges must be nonempty, start at page zero, be strictly
increasing, and fall within `page_count`; all entries are validated even if
they follow the requested page. The applicable range is the last whose `first`
is not greater than `page`.

Each `mulib_pdflabels_range_t` contains `first`, a NUL-terminated `prefix`
(NULL means empty), `style`, and `start`. Numbered styles require `start >= 1`;
the number increases by the page's offset in the range. `NONE` emits only the
prefix and ignores `start`. Styles support decimal, upper and lower Roman,
and upper and lower alphabetic numbering. Alphabetic labels use PDF's repeated
letter convention: A through Z, AA through ZZ, AAA, and so on. Roman labels
are limited to 1–3999. Number overflow, an unsupported style, or insufficient
capacity fails. Capacity includes the terminating NUL. The destination is
unchanged on failure. Inputs and destination must not overlap.

Prefixes are copied as bytes without encoding validation or PDF string decoding.
No PDF number trees, implicit default labels, page-count discovery, Unicode
normalization, reverse lookup, or file modification are provided. Callers must
resolve PDF objects, supply the decoded prefix and explicitly model any desired
default decimal range. There is no allocation or shared state.

## Build and test

From `millstone`:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdflabels.c -o pdflabels-example
./pdflabels-example
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdflabels.c -o test-pdflabels
./test-pdflabels
```
