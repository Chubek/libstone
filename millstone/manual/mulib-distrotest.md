# mulib-distrotest

Evaluate required serial boot milestones in order within an observed trace.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_distrotest(const char *trace,const char *const *milestones,size_t n,size_t *matched);
```
