# mulib-maxsat

Exact bounded weighted partial MaxSAT by enumeration.

Weight zero denotes a hard clause. 2 budget exhausted without optimality.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_maxsat(const int *const *clauses,const size_t *length,const uint32_t *weight,size_t m,size_t vars,uint64_t budget,uint64_t *model,uint64_t *score);
```
