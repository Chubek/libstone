# mulib-fefo

Choose earliest unexpired available lot with stable identifier tie-break.



## API

```c
typedef struct {uint64_t lot,available;int64_t expiry;} mulib_fefo_lot;
int mulib_fefo_select(const mulib_fefo_lot *l,size_t n,int64_t now,size_t *out);
```

Define `MULIB_IMPL_FEFO` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
