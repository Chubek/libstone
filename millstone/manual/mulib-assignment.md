# mulib-assignment

Exact square assignment via bounded subset dynamic programming.

Exact for n<=20 with 2^n entries of scratch. Subset DP interface; the polynomial Hungarian alternative is described below.

## API

```c

int mulib_assignment_solve(const uint32_t *cost,size_t n,uint64_t *dp,size_t cap,size_t *choice,size_t *assignment,uint64_t *total);
```

Define `MULIB_IMPL_ASSIGNMENT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.

## Additional operations

Hungarian alternative uses O(n³) time and O(n) scratch. Each scratch array has n+1 entries; assignment has n. Costs are nonnegative uint32_t. No allocation.

```c

int mulib_assignment_hungarian(const uint32_t *cost,size_t n,int64_t *u,int64_t *v,int64_t *minv,size_t *p,size_t *way,uint8_t *used,size_t *assignment,uint64_t *total);

```
