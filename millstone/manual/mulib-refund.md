# mulib-refund

Allocate incremental refund by original line amount and quantity.



## API

```c
typedef struct {uint32_t charged,quantity,returned;} mulib_refund_line;
int mulib_refund_take(mulib_refund_line *l,uint32_t qty,uint32_t *out);
```

Define `MULIB_IMPL_REFUND` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
