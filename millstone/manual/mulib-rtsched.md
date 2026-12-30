# mulib-rtsched

Fixed-priority selection of ready tasks with stable IDs.

One scheduling decision, lower numeric key wins. Context switches and timers belong to the RTOS.

## API

```c
typedef struct {uint64_t id,priority,remaining;int ready;} mulib_rtsched_task;
int mulib_rtsched_choose(const mulib_rtsched_task *t,size_t n,size_t *out);
```

Define `MULIB_IMPL_RTSCHED` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
