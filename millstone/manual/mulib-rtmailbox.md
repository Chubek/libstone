# mulib-rtmailbox

Bounded single-context FIFO of fixed-width messages.

O(1). Interrupt and concurrent synchronization external.

## API

```c
typedef struct {uint64_t *items;size_t capacity,head,count;} mulib_rtmailbox_state;
int mulib_rtmailbox_push(mulib_rtmailbox_state *s,uint64_t msg);
int mulib_rtmailbox_pop(mulib_rtmailbox_state *s,uint64_t *msg);
```

Define `MULIB_IMPL_RTMAILBOX` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
