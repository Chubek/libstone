# mulib-pkguniverse

Select highest version compatible with a name and architecture.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkguniverse(const char *name,const char *arch,const char *const *names,const char *const *versions,const char *const *arches,size_t n,size_t *out);
```
