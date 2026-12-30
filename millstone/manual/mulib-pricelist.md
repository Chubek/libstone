# mulib-pricelist

Select latest effective versioned SKU price at a supplied instant.



## API

```c
typedef struct {uint64_t sku,version,from,until;uint32_t minor;} mulib_pricelist_price;
int mulib_pricelist_lookup(const mulib_pricelist_price *p,size_t n,uint64_t sku,uint64_t time,mulib_pricelist_price *out);
```

Define `MULIB_IMPL_PRICELIST` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
