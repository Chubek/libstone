# mulib-stockcount

Calculate counted versus expected discrepancy without signed overflow.



## API

```c

int mulib_stockcount_delta(uint64_t expected,uint64_t counted,int64_t *out);
```

Define `MULIB_IMPL_STOCKCOUNT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
