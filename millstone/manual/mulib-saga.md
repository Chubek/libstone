# mulib-saga

Forward and reverse traversal of a linear compensating workflow.

Persist state and step results externally; compensation itself must be idempotent.

## API

```c
typedef struct {size_t steps,completed;int reversing;} mulib_saga_state;
int mulib_saga_next(const mulib_saga_state *s,size_t *step,int *undo);
int mulib_saga_complete(mulib_saga_state *s,size_t step,int success);
```

Define `MULIB_IMPL_SAGA` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
