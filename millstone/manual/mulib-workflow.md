# mulib-workflow

Deterministic state/event transition table with ambiguous transitions rejected.



## API

```c
typedef struct {uint32_t from,event,to;} mulib_workflow_rule;
int mulib_workflow_step(const mulib_workflow_rule *r,size_t n,uint32_t *state,uint32_t event);
```

Define `MULIB_IMPL_WORKFLOW` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
