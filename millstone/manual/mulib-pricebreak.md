# mulib-pricebreak

Choose highest qualifying quantity tier and compute extended price.



## API

```c
typedef struct {uint32_t min_qty,unit_price;} mulib_pricebreak_tier;
int mulib_pricebreak_total(const mulib_pricebreak_tier *t,size_t n,uint32_t qty,uint64_t *out);
```

Define `MULIB_IMPL_PRICEBREAK` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
