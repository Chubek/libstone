# mulib-watchdog

Monotonic liveness deadline accounting.



## API

```c
typedef struct {uint64_t last,timeout;int armed;} mulib_watchdog_state;
int mulib_watchdog_kick(mulib_watchdog_state *s,uint64_t now);
int mulib_watchdog_expired(const mulib_watchdog_state *s,uint64_t now);
```

Define `MULIB_IMPL_WATCHDOG` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
