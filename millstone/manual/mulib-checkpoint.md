# mulib-checkpoint

Advance an ordered processing checkpoint using compare-and-set semantics.



## API

```c

int mulib_checkpoint_advance(uint64_t *value,uint64_t expected,uint64_t next);
```

Define `MULIB_IMPL_CHECKPOINT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
