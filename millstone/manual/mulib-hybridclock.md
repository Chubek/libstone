# mulib-hybridclock

Hybrid logical clock update with supplied physical time.



## API

```c
typedef struct {uint64_t physical;uint32_t logical;} mulib_hybridclock_time;
int mulib_hybridclock_update(mulib_hybridclock_time *local,mulib_hybridclock_time remote,uint64_t wall);
```

Define `MULIB_IMPL_HYBRIDCLOCK` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
