# mulib-cashround

Round a nonnegative amount to nearest cash denomination, ties upward.



## API

```c

int mulib_cashround_nearest(uint32_t amount,uint32_t step,uint32_t *out);
```

Define `MULIB_IMPL_CASHROUND` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
