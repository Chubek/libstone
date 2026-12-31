# mulib-pkgconflict

Find first exclusion edge violated by a candidate selection.

1 consistent, 2 conflict, 0 invalid.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgconflict(const mulib_distro_edge *e,size_t m,const uint8_t *selected,size_t n,size_t *bad);
```
