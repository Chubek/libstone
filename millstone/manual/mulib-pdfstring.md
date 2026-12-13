# mulib-pdfstring

Encode and decode complete PDF string objects as bytes. Include
`mulib-pdfstring.h`, defining `MULIB_IMPL_PDFSTRING` and
`MULIB_IMPL_TYPECORE` in exactly one translation unit each.

## API

- `mulib_pdfstring_encode_literal(const void *bytes, size_t length, mulib_typecore_buf_t *out)`
- `mulib_pdfstring_encode_hex(const void *bytes, size_t length, mulib_typecore_buf_t *out)`
- `mulib_pdfstring_decode(const char *text, size_t length, mulib_typecore_buf_t *out)`

Both encoders append a complete object; the decoder accepts either form. Each
returns 1 on success, 0 on failure. The destination must be a valid typecore
buffer and is unchanged on failure, including its allocation. Free it with
`mulib_typecore_free`. Inputs and outputs are length-delimited; no terminating
NUL is appended. Encoder input may be NULL only if length is zero; decoder
input must be non-NULL. Source may alias the destination.

## Supported grammar

The entire input must be exactly one literal `( ... )` or hexadecimal
`< ... >` string, without outer whitespace, comments, or trailing tokens.
Literal strings support balanced nested parentheses, `\n`, `\r`, `\t`,
`\b`, `\f`, escaped parentheses and backslash, and one to three octal digits
(values above 255 are reduced modulo 256). Backslash before another character
removes the backslash. Backslash followed by CR, LF or CRLF is a line
continuation and emits nothing. Unescaped CR and CRLF become LF; unescaped LF
remains LF. Other unescaped bytes, including NUL, are retained.

Hex strings allow PDF whitespace (NUL, tab, LF, form feed, CR, space) between
digits; an odd final digit is padded with a zero nibble. Other non-hex bytes,
unbalanced parentheses, incomplete objects, and extra input are rejected.
Literal encoding escapes parentheses and backslash and writes non-printable or
non-ASCII bytes as fixed three-digit octal escapes. Hex encoding uses uppercase
digits. Either encoder round-trips arbitrary bytes, but does not preserve the
original spelling.

These are lexical byte codecs, not PDF document parsers. They do not decrypt
strings, apply PDFDocEncoding/Unicode conversion, validate text, impose
implementation-specific string limits, or interpret the resulting bytes.

```sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfstring.c -o /tmp/opencode/test-pdfstring
/tmp/opencode/test-pdfstring
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfstring.c -o /tmp/opencode/example-pdfstring
/tmp/opencode/example-pdfstring
```
