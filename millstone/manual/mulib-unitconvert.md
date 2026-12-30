# mulib-unitconvert

Exact rational conversion for nonnegative integral units.



## API

```c

int mulib_unitconvert_exact(uint32_t count,uint32_t num,uint32_t den,uint32_t *out);
```

Define `MULIB_IMPL_UNITCONVERT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
