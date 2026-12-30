# mulib-quantity

Checked addition for integer quantities with unit identity.



## API

```c
typedef struct {int64_t count;uint32_t unit;} mulib_quantity_value;
int mulib_quantity_add(mulib_quantity_value a,mulib_quantity_value b,mulib_quantity_value *out);
```

Define `MULIB_IMPL_QUANTITY` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
