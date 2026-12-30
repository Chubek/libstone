# mulib-replicalog

Find a contiguous suffix in ordered sequence references.



## API

```c

int mulib_replicalog_suffix(const uint64_t *seq,size_t n,uint64_t checkpoint,size_t *first);
```

Define `MULIB_IMPL_REPLICALOG` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
