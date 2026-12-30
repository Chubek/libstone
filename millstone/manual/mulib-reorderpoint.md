# mulib-reorderpoint

Calculate mean lead-time demand plus safety stock.



## API

```c

int mulib_reorderpoint_estimate(double mean,double lead,double safety,double *out);
```

Define `MULIB_IMPL_REORDERPOINT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
