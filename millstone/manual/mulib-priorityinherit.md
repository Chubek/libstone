# mulib-priorityinherit

Propagate inherited priorities over a wait-for ownership graph.



## API

```c

int mulib_priorityinherit_compute(const uint32_t *base,const size_t *waits,size_t n,uint32_t *effective);
```

Define `MULIB_IMPL_PRIORITYINHERIT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
