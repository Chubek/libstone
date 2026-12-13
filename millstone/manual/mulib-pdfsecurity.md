# mulib-pdfsecurity

**Area:** Output  
**Implementation:** `MULIB_IMPL_PDFSECURITY` (define in exactly one C translation unit)  
**Priority:** P1  
**Status:** usable baseline, NOT necessarily standards complete

## Purpose

Emit a PDF standard security handler dictionary, permission policy and trailer
identifier. This is an encoding helper; it does not derive keys or encrypt
streams.

## API

```c
enum
{
  MULIB_PDFSECURITY_PRINT = 1u << 0,
  MULIB_PDFSECURITY_MODIFY = 1u << 1,
  MULIB_PDFSECURITY_COPY = 1u << 2,
  MULIB_PDFSECURITY_ANNOTATE = 1u << 3,
  MULIB_PDFSECURITY_FILL = 1u << 4,
  MULIB_PDFSECURITY_ACCESSIBILITY = 1u << 5,
  MULIB_PDFSECURITY_ASSEMBLE = 1u << 6,
  MULIB_PDFSECURITY_HIGH_PRINT = 1u << 7,
  MULIB_PDFSECURITY_ALL = 0xFFu
};
int32_t mulib_pdfsecurity_permissions(unsigned grants);
int mulib_pdfsecurity_check(int32_t permissions, unsigned grants);
int mulib_pdfsecurity_dictionary(int revision, unsigned key_bits,
                                 int32_t permissions,
                                 const unsigned char owner[32],
                                 const unsigned char user[32],
                                 mulib_typecore_buf_t *out);
int mulib_pdfsecurity_trailer_id(const unsigned char id[16],
                                 mulib_typecore_buf_t *out);
```

`mulib_pdfsecurity_permissions` maps capability grants to the PDF `/P` value,
including the reserved bits required by the standard security handler.
`mulib_pdfsecurity_check` tests one or more grants against a `/P` value.

`mulib_pdfsecurity_dictionary` accepts revision 2 (40-bit), revision 3
(40 to 128 bits in multiples of 8) or revision 4 (128-bit RC4 crypt filter).
It emits `/Filter /Standard`, the matching `/V` and `/R`, `/P`, and the
caller-supplied 32-byte hexadecimal `/O` and `/U` entries. Revision 4 adds a
`/StdCF` crypt filter with `/StmF` and `/StrF`.

`mulib_pdfsecurity_trailer_id` emits `[<id> <id>]` for a trailer `/ID` array.

Return 1 on success and 0 on failure. Output buffers are unchanged on failure.

## Behavior and limitations

The module formats a standard security dictionary; it deliberately does not
implement MD5, RC4, password padding, owner/user key derivation, per-object
keys, string or stream encryption, decryption, or permission enforcement.
Callers must obtain valid `/O` and `/U` bytes from a PDF security handler and
must encrypt document strings and streams consistently. The legacy standard
security handler is compatibility machinery, not modern cryptography.

## Integrating with MuLIB

The header includes `mulib-typecore.h` and shares the internal
`detail/mulib-pdfemit.h` formatting helpers with the other PDF kernels. Define
`MULIB_IMPL_TYPECORE` once along with `MULIB_IMPL_PDFSECURITY`.

Build the standalone example:

```sh
cc -std=c11 -Wall -Wextra -Ikernels examples/mulib-pdfsecurity.c -lm -o demo
./demo
```

Run its test:

```sh
cc -std=c11 -Wall -Wextra -Ikernels tests/test-pdfsecurity.c -lm -o test
./test
```

## Hardening checklist

- Add boundary, allocation-failure, overflow and malformed-input tests.
- Compare emitted dictionaries with a mature PDF writer.
- Preserve caller-owned vs callee-owned resources in documentation.
- Support deterministic results and failure-atomic writes on all APIs.
- Add integration fixtures for revision 2, 3 and 4 writers.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-pdfsecurity.h`](../kernels/mulib-pdfsecurity.h) |
| Implementation switch | `MULIB_IMPL_PDFSECURITY` |
| Repository-local includes | [mulib-typecore](mulib-typecore.md) |
| Complete example | [`examples/mulib-pdfsecurity.c`](../examples/mulib-pdfsecurity.c) |

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/mulib-pdfsecurity.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
