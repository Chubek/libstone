# mulib-discreteevent

Stable bounded min-heap of events by timestamp and sequence.



## API

```c
typedef struct {uint64_t time,seq,payload;} mulib_discreteevent_event;
int mulib_discreteevent_before(mulib_discreteevent_event a,mulib_discreteevent_event b);
int mulib_discreteevent_push(mulib_discreteevent_event *h,size_t *n,size_t cap,mulib_discreteevent_event e);
int mulib_discreteevent_pop(mulib_discreteevent_event *h,size_t *n,mulib_discreteevent_event *out);
```

Define `MULIB_IMPL_DISCRETEEVENT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
