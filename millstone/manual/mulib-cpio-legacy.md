# mulib-cpio-legacy

Parse an odc CPIO header's file and filename lengths.

ODC header only. Historical binary CPIO remains unsupported.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_cpio_legacy(const char *h,size_t n,uint64_t *namesize,uint64_t *filesize);
```
