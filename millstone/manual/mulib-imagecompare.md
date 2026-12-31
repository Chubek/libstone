# mulib-imagecompare

Locate first differing byte or length mismatch between images.

Byte comparison; semantic filesystem comparison instead uses FSIR.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_imagecompare(const unsigned char *a,size_t na,const unsigned char *b,size_t nb,size_t *first);
```
