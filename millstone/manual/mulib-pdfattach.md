# mulib-pdfattach

Emit PDF embedded-file attachment object bodies into `mulib_typecore_buf_t`.
Define `MULIB_IMPL_TYPECORE` and `MULIB_IMPL_PDFATTACH` in one C11 translation
unit; other translation units include the header without these switches.

## API

```c
typedef struct mulib_pdfattach_entry {
    const char *name;
    size_t filespec_object;
} mulib_pdfattach_entry_t;
int mulib_pdfattach_stream(const void *data, size_t length, const char *mime,
                           mulib_typecore_buf_t *out);
int mulib_pdfattach_filespec(const char *filename, const char *description,
                             size_t stream_object, mulib_typecore_buf_t *out);
int mulib_pdfattach_names(const mulib_pdfattach_entry_t *entries, size_t count,
                          mulib_typecore_buf_t *out);
```

Each function returns 1 on success, appending to `out`, or 0 on failure,
leaving its contents and size unchanged. Buffers must be valid typecore buffers;
the caller owns inputs and output, and frees the latter with
`mulib_typecore_free`. The stream copies exactly `length` raw bytes, including
NULs, with `/Length` excluding the surrounding stream delimiters. `data` may be
NULL for an empty stream. Optional `mime` is a nonempty printable ASCII PDF name
value, escaped as necessary (for example `text/plain` becomes `text#2Fplain`);
the function does not validate MIME grammar.

The file specification names the generation-zero embedded stream object.
`filename` is nonempty UTF-8; `description` is optional UTF-8. Both `/F` and
`/UF` contain the same UTF-16BE text string; `/EF` maps both to the stream.
The name-tree leaf maps nonempty UTF-8 keys to generation-zero file-specification
object references. Keys must be strictly sorted and unique by their UTF-16BE
encoded byte sequence, not by locale or UTF-8 byte order. Invalid UTF-8 is
rejected. Object numbers are 1 through 1,000,000; a leaf has 1 through
1,000,000 entries.

## Integration and limits

These are object **bodies**, not complete indirect objects or a PDF document.
The caller assigns distinct object numbers, wraps bodies in `obj`/`endobj`,
builds the cross-reference and trailer, and connects the name-tree leaf via
the catalog's `/Names << /EmbeddedFiles n 0 R >>`. The caller must ensure
references exist and are consistent. The flat leaf has no `/Limits` or
`/Kids`; for a larger tree the caller must construct the parent nodes and
appropriate limits. Names need not match filenames but should normally do so.

There is no PDF parser, file I/O, compression, checksum, date metadata,
encryption, associated-file relationship, or attachment annotation. No PDF/A
conformance or version selection is provided; `/UF` requires PDF 1.7.
The entire stream and generated object are held in memory during emission.

From `millstone/`:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-pdfattach.c -o test-pdfattach
./test-pdfattach
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/mulib-pdfattach.c -o pdfattach-example
./pdfattach-example
```
