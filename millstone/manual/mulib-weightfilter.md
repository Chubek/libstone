# mulib-weightfilter

Detect stability within a caller-supplied sample window and tolerance.



## API

```c

int mulib_weightfilter_stable(const int32_t *samples,size_t n,uint32_t tolerance,int32_t *out);
```

Define `MULIB_IMPL_WEIGHTFILTER` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
