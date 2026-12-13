# mulib-pdfxref

Serialize classic, textual PDF cross-reference tables. Include
`mulib-pdfxref.h` and define `MULIB_IMPL_PDFXREF` and `MULIB_IMPL_TYPECORE`
in one translation unit each.

`mulib_pdfxref_write(sections, count, out)` appends `xref\n` and one or more
subsections to a valid typecore buffer. It returns 1 on success and 0 on
failure, leaving the entire destination unchanged on failure. No NUL is
appended; free the buffer with `mulib_typecore_free`. Input may alias the
destination. Allocation and size overflow can cause failure.

Each `mulib_pdfxref_section_t` has `first` (a `uint32_t` object number),
`entries`, and nonzero `count`. Sections must be in strictly ascending,
nonoverlapping order, and the final object number must fit `uint32_t`.
Each `mulib_pdfxref_entry_t` contains `field` (a `uint64_t` byte offset for an
in-use object or next-free object number for a free entry), `generation`
(0–65535), and `in_use` (exactly 0 or 1). The field must fit ten decimal digits.
When object zero is included it must be free with generation 65535.

The subsection header uses decimal numbers and LF. Each entry is exactly 20
bytes: ten zero-padded digits, space, five zero-padded generation digits,
space, `n` or `f`, space, LF. Sparse and incremental-update subsections are
supported; object zero need not be present. The caller must provide correct
absolute file offsets, generations, free-list links and document-level object
numbers. Beyond the checks above, this serializer does not validate the free
list, object contents, or PDF version limits. It does not write a trailer,
`startxref`, EOF marker, cross-reference streams, or a complete PDF.

From `millstone/`:

```sh
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfxref.c -o /tmp/opencode/test-pdfxref
/tmp/opencode/test-pdfxref
cc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfxref.c -o /tmp/opencode/example-pdfxref
/tmp/opencode/example-pdfxref
```
