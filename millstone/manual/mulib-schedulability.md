# mulib-schedulability

Fixed-priority response-time analysis for independent periodic constrained-deadline tasks.

Tasks in descending priority order. 1 proved within this model, 2 deadline exceeded, 3 iteration budget, 0 invalid/overflow. Blocking bound supplied externally.

## API

```c
typedef struct {uint64_t execution,period,deadline;} mulib_schedulability_task;
int mulib_schedulability_check(const mulib_schedulability_task *t,size_t n,uint64_t blocking,size_t budget,uint64_t *response);
```

Define `MULIB_IMPL_SCHEDULABILITY` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
