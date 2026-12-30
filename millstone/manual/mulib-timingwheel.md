# mulib-timingwheel

Bounded single-level timer bucket with absolute deadline scan.

Flat absolute deadline scan O(n), not hierarchical timer implementation.

## API

```c
typedef struct {uint64_t id,deadline;int active;} mulib_timingwheel_timer;
int mulib_timingwheel_insert(mulib_timingwheel_timer *t,size_t n,uint64_t id,uint64_t deadline);
int mulib_timingwheel_pop(mulib_timingwheel_timer *t,size_t n,uint64_t now,uint64_t *id);
```

Define `MULIB_IMPL_TIMINGWHEEL` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
