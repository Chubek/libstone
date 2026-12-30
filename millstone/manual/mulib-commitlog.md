# mulib-commitlog

Track a bounded prepare/commit/abort record state machine.

Pure state machine; caller journals transitions and recovers records.

## API

```c
typedef enum {mulib_commitlog_EMPTY,mulib_commitlog_PREPARED,mulib_commitlog_COMMITTED,mulib_commitlog_ABORTED} mulib_commitlog_phase;
typedef struct {uint64_t tx;mulib_commitlog_phase phase;} mulib_commitlog_state;
int mulib_commitlog_transition(mulib_commitlog_state *s,uint64_t id,mulib_commitlog_phase phase);
```

Define `MULIB_IMPL_COMMITLOG` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
