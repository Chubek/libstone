# mulib-pdfsignature

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFSIGNATURE` (define in exactly one C translation unit)  
**Priority:** P1  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Emit unsigned signature widget annotations, detached signature dictionaries
and `/ByteRange` placeholders for a later signing step.

## API

```c
int mulib_pdfsignature_field(const char *name, unsigned page_object,
                             int left, int bottom, int right, int top,
                             mulib_typecore_buf_t *out);
int mulib_pdfsignature_dictionary(const char *subfilter,
                                  const char *contents_hex,
                                  const size_t byte_range[4],
                                  mulib_typecore_buf_t *out);
int mulib_pdfsignature_byte_range(size_t file_size, size_t contents_offset,
                                  size_t contents_length,
                                  size_t byte_range[4]);
```

`mulib_pdfsignature_field` emits a widget annotation with `/FT /Sig`, a
literal field name, a positive-area `/Rect`, a `/P` page reference and
`/F 4` (print). The body omits `/V`, so the field is unsigned.

`mulib_pdfsignature_dictionary` emits a `/Sig` dictionary with `/Filter
/Adobe.PPKLite`, the supplied `/SubFilter`, `/ByteRange` and a hexadecimal
`/Contents` string. `contents_hex` contains hex digits without angle brackets
and must have even length.

`mulib_pdfsignature_byte_range` fills `{0, offset, offset + length,
file_size - (offset + length)}` for a detached signature placeholder. A
nonempty placeholder must fit inside the file.

Return 1 on success and 0 on failure. Output buffers are unchanged on failure.

## Behavior and limitations

This module formats signature fields and dictionaries. It does not create or
validate CMS/PKCS#7 signatures, digest bytes, manage certificates, build a
document security store, or update the cross-reference table after signing.
The caller must reserve a fixed-size `/Contents` placeholder, compute the
digest over the two byte ranges, and insert the encoded signature.

## Integrating with MuLIB

The header includes `mulib-typecore.h` and shares the internal
`detail/mulib-pdfemit.h` formatting helpers with the other PDF kernels. Define
`MULIB_IMPL_TYPECORE` once along with `MULIB_IMPL_PDFSIGNATURE`.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfsignature.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdfsignature.c -lm -o test
./test
```

## Hardening checklist

- Add boundary, allocation-failure, overflow and malformed-input tests.
- Compare field and dictionary output with a mature PDF signer.
- Preserve caller-owned vs callee-owned resources in documentation.
- Support deterministic results and failure-atomic writes on all APIs.
- Add integration fixtures for incremental-update signing.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-pdfsignature.h`](../kernels/mulib-pdfsignature.h) |
| Implementation switch | `MULIB_IMPL_PDFSIGNATURE` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdfsignature.c`](../examples/mulib-pdfsignature.c) |

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdfsignature.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
