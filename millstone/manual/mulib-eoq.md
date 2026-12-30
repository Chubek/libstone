# mulib-eoq

Economic order quantity with positive holding and order costs.



## API

```c

int mulib_eoq_estimate(double demand,double order_cost,double holding,double *out);
```

Define `MULIB_IMPL_EOQ` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
