# mulib-shelflabel

Track monotonic label price revision and matching acknowledgements.

No RF vendor protocol.

## API

```c
typedef struct {uint64_t desired,ack;uint32_t minor;} mulib_shelflabel_state;
int mulib_shelflabel_update(mulib_shelflabel_state *s,uint64_t version,uint32_t minor);
int mulib_shelflabel_ack(mulib_shelflabel_state *s,uint64_t version);
```

Define `MULIB_IMPL_SHELFLABEL` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
