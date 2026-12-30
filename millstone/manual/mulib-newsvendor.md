# mulib-newsvendor

Empirical critical-fractile order quantity from sorted demand samples.



## API

```c

int mulib_newsvendor_choose(const uint32_t *sorted,size_t n,double under,double over,uint32_t *out);
```

Define `MULIB_IMPL_NEWSVENDOR` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
