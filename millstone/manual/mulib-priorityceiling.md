# mulib-priorityceiling

Compute an immediate ceiling effective priority for active held resources.

Priority bookkeeping only; lock admission and deadlock policy external.

## API

```c

uint32_t mulib_priorityceiling_effective(uint32_t base,const uint32_t *ceilings,const uint8_t *held,size_t n);
```

Define `MULIB_IMPL_PRIORITYCEILING` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
