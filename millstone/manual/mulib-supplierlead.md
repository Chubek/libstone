# mulib-supplierlead

Online mean and sample variance of supplier lead-time observations.



## API

```c
typedef struct {uint64_t n;double mean,m2;} mulib_supplierlead_state;
int mulib_supplierlead_add(mulib_supplierlead_state *s,double v);
int mulib_supplierlead_variance(const mulib_supplierlead_state *s,double *out);
```

Define `MULIB_IMPL_SUPPLIERLEAD` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
