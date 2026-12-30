# mulib-shelflife

Remaining life in caller-supplied monotonic units and expiry classification.



## API

```c

int mulib_shelflife_remaining(uint64_t expiry,uint64_t now,uint64_t *out);
```

Define `MULIB_IMPL_SHELFLIFE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
