# mulib-dvifont

**Area:** Output  
**Implementation:** `MULIB_IMPL_DVIFONT` (define in exactly one C translation unit)  
**Priority:** P0  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Read binary font data and resolve DVI character advances from TeX Font Metric (TFM) files.

## API

```c
typedef struct mulib_dvifont_view { mulib_typecore_slice_t bytes; } mulib_dvifont_view_t;
int mulib_dvifont_open(mulib_dvifont_view_t *v, const void *bytes, size_t size);
int mulib_dvifont_read_u16(const mulib_dvifont_view_t *v, size_t offset, uint16_t *value);
int mulib_dvifont_read_u32(const mulib_dvifont_view_t *v, size_t offset, uint32_t *value);
int mulib_dvifont_slice(const mulib_dvifont_view_t *v, size_t offset, size_t length, mulib_typecore_slice_t *out);
int mulib_dvifont_tfm_load(mulib_typecore_slice_t tfm, uint32_t scale, mulib_dvifont_tfm_t *out);
int mulib_dvifont_tfm_advance(const mulib_dvifont_tfm_t *tfm, uint32_t code, int32_t *out);
```

## Behavior and limitations

Pass the TFM bytes and the scale from a DVI font definition (`0 < scale < 2^27`) to
`mulib_dvifont_tfm_load`. The result owns its checksum and byte-indexed metrics;
the original bytes can be discarded. The caller can compare the checksum with the
DVI font definition when both checksums are nonzero.

`mulib_dvifont_tfm_advance` returns a signed advance in DVI units, using TeX's
integer scaling. A zero width-table index indicates a missing character; a
nonzero index can refer to an advance of zero. Both calls return 1 on success
or 0 on failure and leave the output unchanged on failure.

The loader checks the declared table layout, the character range, width indexes,
and width encodings. It permits trailing bytes after the declared tables. It
does not interpret other metrics, ligature or kern programs, or glyph outlines.

## Integrating with MuLIB

The header includes `mulib-typecore.h`, which provides allocation-checked byte buffers and portable endian helpers. No third-party runtime library is needed for these baseline functions. Define `MULIB_IMPL_TYPECORE` once along with one implementation switch for each used module; additional translation units should include declarations only.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-dvifont.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-dvifont.c -lm -o test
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
| Header | [`kernels/mulib-dvifont.h`](../kernels/mulib-dvifont.h) |
| Implementation switch | `MULIB_IMPL_DVIFONT` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-dvifont.c`](../examples/mulib-dvifont.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-dvifont.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
