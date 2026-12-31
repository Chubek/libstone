# mulib-readiness

Accept a ready signal only from the expected generation and before deadline.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_readiness(uint64_t expected,uint64_t observed,uint64_t now,uint64_t deadline,int ready);
```
