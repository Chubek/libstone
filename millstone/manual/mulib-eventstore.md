# mulib-eventstore

In-memory optimistic stream revision tracking.



## API

```c
typedef struct {uint64_t stream,revision;} mulib_eventstore_version;
int mulib_eventstore_advance(mulib_eventstore_version *v,uint64_t expected,uint64_t count);
```

Define `MULIB_IMPL_EVENTSTORE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
