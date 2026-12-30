# mulib-percentage

Checked basis-point calculation with floor rounding.



## API

```c

int mulib_percentage_floor(uint32_t amount,uint32_t basis_points,uint32_t *out);
```

Define `MULIB_IMPL_PERCENTAGE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
