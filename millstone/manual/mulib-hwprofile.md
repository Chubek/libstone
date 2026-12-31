# mulib-hwprofile

Select hardware profile with exact architecture and required feature bits.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_hwprofile(unsigned target,const unsigned *arch,const uint64_t *requires,size_t n,uint64_t available,size_t *out);
```
