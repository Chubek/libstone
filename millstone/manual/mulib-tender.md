# mulib-tender

Sum tendered amounts and report outstanding balance or change.



## API

```c

int mulib_tender_settle(uint64_t due,const uint64_t *parts,size_t n,uint64_t *remaining,uint64_t *change);
```

Define `MULIB_IMPL_TENDER` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
