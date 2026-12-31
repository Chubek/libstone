# mulib-pkgversion

Compare epoch then mixed numeric/text package version segments.

Native comparator. Does not claim Debian or RPM version compatibility.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgversion_compare(uint64_t ea,const char *a,uint64_t eb,const char *b);
```
