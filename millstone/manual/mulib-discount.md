# mulib-discount

Cap a rational basis-point discount against a line and ceiling.



## API

```c

int mulib_discount_apply(uint32_t subtotal,uint32_t bp,uint32_t ceiling,uint32_t *adjustment,uint32_t *net);
```

Define `MULIB_IMPL_DISCOUNT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
