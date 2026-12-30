# mulib-shrinkage

Estimate unit and fractional stock shortfall.



## API

```c

int mulib_shrinkage_measure(uint64_t expected,uint64_t actual,uint64_t *missing,double *rate);
```

Define `MULIB_IMPL_SHRINKAGE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
