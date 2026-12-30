# mulib-currency

Validate currency codes and look up caller-supplied rational exchange rates.

Codes are exactly three uppercase bytes, without terminator. Rates are supplied by the caller; no network or market data.

## API

```c
typedef struct {char from[3],to[3];uint32_t numerator,denominator;} mulib_currency_rate;
int mulib_currency_find(const mulib_currency_rate *rates,size_t n,const char from[3],const char to[3],mulib_currency_rate *out);
```

Define `MULIB_IMPL_CURRENCY` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
