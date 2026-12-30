# mulib-money-allocate

Exact nonnegative proportional integer allocation with deterministic remainder distribution.

Largest remainder method, O(n²) worst case, stable ties. Nonnegative amounts up to UINT32_MAX.

## API

```c

int mulib_money_allocate_split(uint32_t total,const uint32_t *weights,size_t n,uint32_t *out);
```

Define `MULIB_IMPL_MONEY_ALLOCATE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
