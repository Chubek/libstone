# mulib-quoteversion

Validate a captured quote against product version, policy version and expiry.



## API

```c
typedef struct {uint64_t sku,price,policy,expires;} mulib_quoteversion_quote;
int mulib_quoteversion_valid(mulib_quoteversion_quote q,uint64_t sku,uint64_t price,uint64_t policy,uint64_t now);
```

Define `MULIB_IMPL_QUOTEVERSION` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
