# mulib-receipt

Calculate structured receipt totals with checked arithmetic.



## API

```c
typedef struct {uint32_t subtotal,discount,tax;} mulib_receipt_line;
typedef struct {uint64_t subtotal,discount,tax,total;} mulib_receipt_totals;
int mulib_receipt_sum(const mulib_receipt_line *l,size_t n,mulib_receipt_totals *out);
```

Define `MULIB_IMPL_RECEIPT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
