# mulib-knapsack

Exact value-only integer knapsack with bounded or unbounded multiplicity.



## API

```c

int mulib_knapsack_solve(const uint32_t *w,const uint32_t *v,const uint32_t *limit,size_t n,size_t capacity,uint64_t *dp,size_t len,uint64_t *out);
```

Define `MULIB_IMPL_KNAPSACK` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
