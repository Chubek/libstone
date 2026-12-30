# mulib-decimal

Checked fixed-scale decimal addition and multiplication.

Scale 0–18. Addition requires equal scale; multiplication retains the sum of input scales. No implicit rounding.

## API

```c
typedef struct {int64_t coefficient; uint8_t scale;} mulib_decimal_value;
int mulib_decimal_add(mulib_decimal_value a,mulib_decimal_value b,mulib_decimal_value *out);
int mulib_decimal_mul(mulib_decimal_value a,mulib_decimal_value b,mulib_decimal_value *out);
```

Define `MULIB_IMPL_DECIMAL` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
