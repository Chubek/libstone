# mulib-bundleprice

Calculate repeated equal-item bundle price plus remainder.



## API

```c

int mulib_bundleprice_total(uint32_t qty,uint32_t bundle_qty,uint32_t bundle_price,uint32_t unit_price,uint64_t *out);
```

Define `MULIB_IMPL_BUNDLEPRICE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
