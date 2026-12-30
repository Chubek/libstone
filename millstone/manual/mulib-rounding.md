# mulib-rounding

Integer ratio rounding with explicit signed tie rules.

Returns 1 on success. Positive denominator. Half-up ties toward positive infinity, half-down toward negative infinity. Failure leaves output untouched.

## API

```c
typedef enum { mulib_rounding_FLOOR, mulib_rounding_CEIL, mulib_rounding_TRUNC, mulib_rounding_AWAY, mulib_rounding_HALF_UP, mulib_rounding_HALF_DOWN, mulib_rounding_HALF_EVEN, mulib_rounding_EXACT } mulib_rounding_mode;
int mulib_rounding_div(int64_t n,int64_t d,mulib_rounding_mode m,int64_t *out);
```

Define `MULIB_IMPL_ROUNDING` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
