# mulib-lz4

LZ4 block decoder and literal-only block encoder.

Raw LZ4 blocks. Literal-only encoding is interoperable but does not compress. Frame format remains separate.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_lz4_decode(const unsigned char *p,size_t n,unsigned char *o,size_t cap,size_t *used);
int mulib_lz4_literal(const unsigned char *p,size_t n,unsigned char *o,size_t cap,size_t *used);
```
