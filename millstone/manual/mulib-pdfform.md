# mulib-pdfform

Emit simple PDF AcroForm text-field and form dictionary bodies. Define
`MULIB_IMPL_TYPECORE` and `MULIB_IMPL_PDFFORM` in exactly one C translation
unit; include `kernels/mulib-pdfform.h` normally elsewhere. No third-party
library is required.

## API

`mulib_pdfform_text_field(const mulib_pdfform_text_t *field, mulib_typecore_buf_t *out)`
appends a combined terminal `/Tx` field and widget annotation dictionary.
Its `name` is a nonempty UTF-8 partial field name without a period; `value` is
UTF-8 or NULL to omit `/V`. Both are encoded as UTF-16BE PDF text strings.
Inputs are NUL-terminated, so embedded NUL cannot be represented.
`page_object` must be nonzero; the integer rectangle must have positive width
and height. `flags` accepts only `MULIB_PDFFORM_READ_ONLY`,
`MULIB_PDFFORM_REQUIRED`, `MULIB_PDFFORM_MULTILINE`, and
`MULIB_PDFFORM_PASSWORD`, combined with `|`. `max_length` sets `/MaxLen` when
nonzero; it does not truncate or validate the supplied value.

`mulib_pdfform_acroform(const unsigned *field_objects, size_t count, unsigned
font_object, mulib_typecore_buf_t *out)` appends a form dictionary listing a
nonempty array of nonzero object numbers and a nonzero font object number.
It registers the font as `/Helv`, sets `/DA` to `/Helv 12 Tf 0 g`, and requests
viewer-generated appearances with `/NeedAppearances true`.

Both functions return 1 on success, 0 on invalid input or allocation failure.
They append to an initialized typecore buffer and leave it unchanged on
failure. Free it with `mulib_typecore_free`. All references use generation 0.

## Integration and limits

These are dictionary bodies, not indirect objects or a complete PDF. The
caller supplies object wrappers, cross references, a suitable font object,
places each widget reference in its page's `/Annots`, and connects the form
dictionary to the catalog's `/AcroForm`. Ensure unique field names and object
references; neither uniqueness nor referenced object validity is checked.
Only flat, combined text widgets are emitted, not hierarchical fields,
checkboxes, choice fields, JavaScript, or XFA. No appearance streams are
generated, so viewer support for `/NeedAppearances` and font glyph coverage
determine whether and how values display; `/NeedAppearances` is deprecated in
PDF 2.0. This is not a PDF parser, editor, validator, or PDF/A solution.
Password values are still stored as plaintext PDF strings and are not secure.

From `millstone/`:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfform.c -o test-pdfform
./test-pdfform
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfform.c -o demo
./demo
```
