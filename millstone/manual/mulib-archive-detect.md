# mulib-archive-detect

Recognize common archive and compression signatures.

1 CPIO, 2 gzip, 3 Zstd, 4 XZ, 5 ar, 6 USTAR, 7 ZIP; signature detection does not validate contents.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_archive_detect(const unsigned char *p,size_t n);
```
