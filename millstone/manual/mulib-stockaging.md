# mulib-stockaging

Aggregate quantities into age buckets with increasing upper boundaries.



## API

```c

int mulib_stockaging_bucket(const uint64_t *age,const uint32_t *qty,size_t n,const uint64_t *upper,size_t cuts,uint64_t *out);
```

Define `MULIB_IMPL_STOCKAGING` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
