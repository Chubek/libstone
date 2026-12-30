# mulib-statereplay

Replay contiguous event references through a host callback.

Partial progress on callback failure; host commits effects and checkpoints atomically for durability.

## API

```c
typedef struct {uint64_t seq,payload;} mulib_statereplay_event;
typedef int (*mulib_statereplay_apply_fn)(void *,const mulib_statereplay_event *);
int mulib_statereplay_replay(const mulib_statereplay_event *e,size_t n,uint64_t *checkpoint,mulib_statereplay_apply_fn apply,void *ctx);
```

Define `MULIB_IMPL_STATEREPLAY` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
