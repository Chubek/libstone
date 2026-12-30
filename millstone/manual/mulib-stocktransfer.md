# mulib-stocktransfer

Track sent, received, lost and remaining quantities.



## API

```c
typedef struct {uint64_t sent,received,lost;} mulib_stocktransfer_state;
int mulib_stocktransfer_record(mulib_stocktransfer_state *s,uint64_t qty,int loss);
int mulib_stocktransfer_remaining(const mulib_stocktransfer_state *s,uint64_t *out);
```

Define `MULIB_IMPL_STOCKTRANSFER` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
