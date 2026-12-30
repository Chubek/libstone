# mulib-eventlog

Append sequence-numbered bounded byte records through a caller supplied durable append callback.

Adapter must durably append atomically and return success only for a known commit; resolve unknown outcomes externally. No storage engine.

## API

```c
typedef int (*mulib_eventlog_append_fn)(void *,uint64_t,const uint8_t *,size_t);
typedef struct {uint64_t last;void *ctx;mulib_eventlog_append_fn append;} mulib_eventlog_log;
int mulib_eventlog_write(mulib_eventlog_log *l,const uint8_t *bytes,size_t n,uint64_t *seq);
```

Define `MULIB_IMPL_EVENTLOG` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
