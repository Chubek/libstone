# mulib-pdfname

Encode and decode complete PDF name objects as byte sequences. Include
`mulib-pdfname.h`, defining `MULIB_IMPL_PDFNAME` and `MULIB_IMPL_TYPECORE`
in exactly one translation unit each.

## API

- `mulib_pdfname_encode(const void *bytes, size_t length, mulib_typecore_buf_t *out)`
- `mulib_pdfname_decode(const char *text, size_t length, mulib_typecore_buf_t *out)`

Both append to a valid typecore buffer and return 1 on success, 0 on failure.
On failure the destination is unchanged, including its allocation. The caller
owns the buffer and frees it with `mulib_typecore_free`. Lengths are explicit;
no terminating NUL is appended. Encoding permits a NULL input only at length
zero; decoding requires a non-NULL input. Source may alias the destination.

## Scope

Input to decode must be exactly one name including its initial `/`; no
surrounding whitespace, comments, or trailing tokens are consumed. Empty names
are accepted. Raw PDF whitespace and delimiters are rejected; `#` must be
followed by exactly two hexadecimal digits (either case). Escaped and raw
non-ASCII bytes are accepted. A zero byte, even escaped as `#00`, is rejected.
The encoder uses uppercase `#XX` for whitespace, delimiters, `#`, control
bytes and bytes outside printable ASCII. It does not impose a PDF-version or
implementation-specific name length limit, validate text encodings, interpret
names semantically, or parse a larger PDF document.

```sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfname.c -o /tmp/opencode/test-pdfname
/tmp/opencode/test-pdfname
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfname.c -o /tmp/opencode/example-pdfname
/tmp/opencode/example-pdfname
```
