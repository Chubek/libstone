# mulib-product-code

Classify checked GTIN and local alphanumeric product identifiers.



## API

```c
typedef enum {mulib_product_code_INVALID,mulib_product_code_GTIN,mulib_product_code_LOCAL} mulib_product_code_kind;
mulib_product_code_kind mulib_product_code_classify(const char *s,size_t n);
```

Define `MULIB_IMPL_PRODUCT_CODE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
