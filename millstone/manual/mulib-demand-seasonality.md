# mulib-demand-seasonality

Compute phase means and multiplicative seasonal factors for complete periods.



## API

```c

int mulib_demand_seasonality_factors(const double *x,size_t n,size_t period,double *out);
```

Define `MULIB_IMPL_DEMAND_SEASONALITY` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
