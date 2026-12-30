# mulib-virtualclock

Advance deterministic virtual time with checked addition and monotonic seek.



## API

```c

int mulib_virtualclock_advance(uint64_t *t,uint64_t delta);
int mulib_virtualclock_seek(uint64_t *t,uint64_t deadline);
```

Define `MULIB_IMPL_VIRTUALCLOCK` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
