# mulib-promotion

Choose the best eligible single nonstacking percent or fixed discount.

Best single offer only. Eligibility supplied by caller; stacking and combinatorial offers are higher-level.

## API

```c
typedef struct {uint64_t id;uint32_t min_subtotal,value;int percent;int eligible;} mulib_promotion_rule;
int mulib_promotion_best(const mulib_promotion_rule *r,size_t n,uint32_t subtotal,uint32_t *discount,uint64_t *id);
```

Define `MULIB_IMPL_PROMOTION` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
