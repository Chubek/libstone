# mulib-workforce

Evaluate shift coverage against per-slot minimum staffing.

Coverage evaluation only, no shift search.

## API

```c
typedef struct {size_t first,last;uint32_t staff;} mulib_workforce_shift;
int mulib_workforce_coverage(const mulib_workforce_shift *s,size_t n,const uint32_t *demand,size_t slots,uint64_t *coverage,uint64_t *shortage);
```

Define `MULIB_IMPL_WORKFORCE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
