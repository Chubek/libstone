# mulib-pkgexplain

Locate first selected package with an unsatisfied alternative group.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgexplain(const size_t *owner,const size_t *offset,const size_t *providers,size_t groups,size_t provider_count,const uint8_t *selected,size_t n,size_t *bad);
```
