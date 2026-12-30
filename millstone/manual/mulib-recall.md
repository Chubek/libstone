# mulib-recall

Aggregate matching-lot custody quantities and unconfirmed locations.



## API

```c
typedef struct {uint64_t lot,quantity;int confirmed;} mulib_recall_custody;
int mulib_recall_totals(const mulib_recall_custody *c,size_t n,uint64_t lot,uint64_t *confirmed,uint64_t *unknown);
```

Define `MULIB_IMPL_RECALL` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
