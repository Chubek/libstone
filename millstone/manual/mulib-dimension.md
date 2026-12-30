# mulib-dimension

Seven-base SI dimension exponent algebra.



## API

```c
typedef struct {int8_t e[7];} mulib_dimension_value;
int mulib_dimension_combine(mulib_dimension_value a,mulib_dimension_value b,int divide,mulib_dimension_value *out);
```

Define `MULIB_IMPL_DIMENSION` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
