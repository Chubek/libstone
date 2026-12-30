# mulib-devicestate

Device lifecycle state with boot generation and freshness checks.



## API

```c
typedef struct {uint64_t generation,seq,last;int online;} mulib_devicestate_state;
int mulib_devicestate_boot(mulib_devicestate_state *s,uint64_t generation,uint64_t now);
int mulib_devicestate_observe(mulib_devicestate_state *s,uint64_t generation,uint64_t seq,uint64_t now);
int mulib_devicestate_fresh(const mulib_devicestate_state *s,uint64_t now,uint64_t max_age);
```

Define `MULIB_IMPL_DEVICESTATE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
