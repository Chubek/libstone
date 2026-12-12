# mulib-pdfimage

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFIMAGE` (define in exactly one C translation unit)  
**Priority:** P1  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Raw 8-bit image XObject emission and binary inspection.

## API

```c
typedef struct mulib_pdfimage_view { mulib_typecore_slice_t bytes; } mulib_pdfimage_view_t;
int mulib_pdfimage_open(mulib_pdfimage_view_t *v, const void *bytes, size_t size);
int mulib_pdfimage_read_u16(const mulib_pdfimage_view_t *v, size_t offset, uint16_t *value);
int mulib_pdfimage_read_u32(const mulib_pdfimage_view_t *v, size_t offset, uint32_t *value);
int mulib_pdfimage_slice(const mulib_pdfimage_view_t *v, size_t offset, size_t length, mulib_typecore_slice_t *out);
```

## PDF emission

```c
int mulib_pdfimage_xobject(const mulib_pdfimage_view_t *v, size_t width, size_t height,
                           unsigned channels, mulib_typecore_buf_t *out);
```

Supply tightly packed top-down rows. Channels 1, 3 and 4 select DeviceGray, DeviceRGB and DeviceCMYK. No alpha or compression. The byte count must match exactly.

Return 1 on success and 0 on failure. Output buffers retain their original bytes on failure.

## Behavior and limitations

Basic bounded binary substrate for output pdfimage structures; decoding all semantics/encodings is not implemented.

The public API validates arguments and most size/range boundaries; check integer and memory errors, and do not assume advanced standard conformance. For untrusted files or documents, add fuzzing and independent-format validation before production deployment.

## Integrating with MuLIB

The header includes `mulib-typecore.h`, which provides allocation-checked byte buffers and portable endian helpers. No third-party runtime library is needed for these baseline functions. Define `MULIB_IMPL_TYPECORE` once along with one implementation switch for each used module; additional translation units should include declarations only.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfimage.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdfimage.c -lm -o test
./test
```

## Hardening checklist

- Add boundary, allocation-failure, overflow and malformed-input tests.
- Compare with a mature reference implementation whenever the domain has a normative file format or algorithm.
- Preserve caller-owned vs callee-owned resources in documentation.
- Support deterministic results and failure-atomic writes on all APIs.
- Add integration fixtures for every dependent format and target.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-pdfimage.h`](../kernels/mulib-pdfimage.h) |
| Implementation switch | `MULIB_IMPL_PDFIMAGE` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdfimage.c`](../examples/mulib-pdfimage.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdfimage.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
