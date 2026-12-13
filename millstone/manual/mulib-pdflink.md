# mulib-pdflink

Emit complete PDF Link annotation dictionary bodies. Include `mulib-pdflink.h`
and define `MULIB_IMPL_PDFLINK` and `MULIB_IMPL_TYPECORE` in one translation
unit each. Only libc and typecore are required; no other PDF kernel is needed.

```c
mulib_typecore_buf_t out = {0};
int ok = mulib_pdflink_uri(72, 700, 200, 720, "https://example.com/", &out);
mulib_typecore_free(&out);
```

The three functions have the same four integer rectangle coordinates (left,
bottom, right, top), a target, and an output buffer. Rectangles must have
positive area and use page default user-space units.

* `mulib_pdflink_uri(..., const char *uri, out)` emits a URI action. The URI is
  a nonempty, NUL-terminated sequence of printable ASCII bytes without spaces;
  callers must supply any required percent encoding and validate the URI scheme
  and syntax themselves. Bytes are hex-encoded to prevent PDF syntax injection.
* `mulib_pdflink_named(..., const char *name, out)` emits a named destination
  string encoded from nonempty, valid UTF-8 as UTF-16BE with BOM. The caller
  must define the exact same PDF string in a destination name tree.
* `mulib_pdflink_page(..., size_t page, out)` emits a `/Fit` destination to a
  page object numbered 1 through 8388607, generation zero. The caller is
  responsible for ensuring the referenced page exists.

All emit an invisible border (`/Border [0 0 0]`). Append the body as an indirect
object and add its reference to the page's `/Annots` array. The functions do
not create page objects, actions other than URI, appearance streams, named
destination trees, arbitrary destination arrays, or full PDF files.

Returns 1 on success, 0 on invalid input or allocation failure. The initialized
output buffer is appended to without a terminating NUL and its contents, size,
and allocation are unchanged on failure. User-supplied target strings must be
NUL-terminated and remain valid throughout the call.

From `millstone/`:

```sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdflink.c -o /tmp/pdflink
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdflink.c -o /tmp/test-pdflink
/tmp/test-pdflink
```
