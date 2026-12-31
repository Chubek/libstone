# mulib-pkgcnf

Translate a dependency with alternative providers into one CNF clause.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgcnf(size_t owner,const size_t *providers,size_t n,int *out,size_t cap,size_t *used);
```
