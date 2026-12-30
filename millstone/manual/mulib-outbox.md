# mulib-outbox

Track pending outgoing record references with explicit acknowledgment.

Record references only; caller persists outbox atomically with business changes.

## API

```c
typedef struct {uint64_t id,payload;int acked;} mulib_outbox_record;
int mulib_outbox_enqueue(mulib_outbox_record *r,size_t *n,size_t cap,uint64_t id,uint64_t payload);
int mulib_outbox_ack(mulib_outbox_record *r,size_t n,uint64_t id);
int mulib_outbox_next(const mulib_outbox_record *r,size_t n,size_t *index);
```

Define `MULIB_IMPL_OUTBOX` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
