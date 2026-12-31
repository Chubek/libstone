# mulib-restartpolicy

Compute capped exponential restart delay and enforce retry budget.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_restartpolicy(uint64_t initial,uint64_t maximum,unsigned attempt,unsigned limit,uint64_t *delay);
```
