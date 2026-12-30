# mulib-basket

Merge quantities by product and quote identity in a bounded basket.



## API

```c
typedef struct {uint64_t sku,quote;uint32_t qty;} mulib_basket_line;
int mulib_basket_add(mulib_basket_line *lines,size_t *n,size_t cap,mulib_basket_line line);
int mulib_basket_remove(mulib_basket_line *lines,size_t *n,size_t i,uint32_t qty);
```

Define `MULIB_IMPL_BASKET` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
