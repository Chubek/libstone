# mulib-pkgautodeps

Map required SONAME strings to unique package providers.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgautodeps(const char *const *needs,size_t n,const char *const *sonames,const uint64_t *owner,size_t m,uint64_t *out,size_t *used);
```
