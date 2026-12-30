# mulib-gaptracker

Track out-of-order sequences in a bounded 64-entry window.



## API

```c
typedef struct {uint64_t contiguous,mask;} mulib_gaptracker_state;
int mulib_gaptracker_observe(mulib_gaptracker_state *s,uint64_t seq);
```

Define `MULIB_IMPL_GAPTRACKER` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
