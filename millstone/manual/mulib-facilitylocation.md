# mulib-facilitylocation

Exact single-facility selection with weighted distances and opening costs.



## API

```c

int mulib_facilitylocation_choose(const uint32_t *dist,const uint32_t *demand,const uint64_t *opening,size_t facilities,size_t clients,size_t *best,uint64_t *total);
```

Define `MULIB_IMPL_FACILITYLOCATION` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
