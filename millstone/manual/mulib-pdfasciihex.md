# mulib-pdfasciihex

Encode or decode the bytes of a PDF `ASCIIHexDecode` filter independently of
PDF parsing. Include `mulib-pdfasciihex.h` and define `MULIB_IMPL_PDFASCIIHEX`
and `MULIB_IMPL_TYPECORE` in one translation unit each.

```c
int mulib_pdfasciihex_encode(const void *data, size_t length, mulib_typecore_buf_t *out);
int mulib_pdfasciihex_decode(const void *data, size_t length, mulib_typecore_buf_t *out);
```

Both append to a valid typecore buffer and return 1 on success, 0 on failure.
No NUL terminator is appended. On failure, the destination including its
contents, size and capacity is unchanged. Input may alias the destination;
NULL input is allowed only with zero length. Free buffers with
`mulib_typecore_free`. Allocation and size overflow can cause failure.

Encoding emits uppercase hexadecimal followed by `>`; even empty input
produces `>`. Decoding requires a `>` end marker, accepts both cases and
PDF whitespace (NUL, tab, LF, form feed, CR and space), and pads an odd last
hex digit with a low zero nibble. Only whitespace may follow the marker. It
rejects missing markers, invalid bytes, extra markers and other trailing data.
This strict whole-input contract is not a streaming parser: slice the encoded
filter data at its end marker before passing any following PDF syntax. It does
not parse `<...>` PDF hex string delimiters, apply other filters, or inspect a
PDF document.

From `millstone/`:

```sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfasciihex.c -o /tmp/opencode/test-pdfasciihex
/tmp/opencode/test-pdfasciihex
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfasciihex.c -o /tmp/opencode/example-pdfasciihex
/tmp/opencode/example-pdfasciihex
```
