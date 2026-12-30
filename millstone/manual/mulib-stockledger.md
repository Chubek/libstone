# mulib-stockledger

In-memory conserved stock movement ledger with duplicate identity checks.

Account zero is the external source/sink; positive accounts cannot go negative. 1 commits, 2 identical retry, 0 rejects. O(n), caller persists state.

## API

```c
typedef struct {uint64_t id,source,destination,resource,lot;uint32_t quantity;} mulib_stockledger_move;
typedef struct {mulib_stockledger_move *data;size_t count,capacity;} mulib_stockledger_ledger;
int mulib_stockledger_balance(const mulib_stockledger_ledger *l,uint64_t account,uint64_t resource,uint64_t lot,int64_t *out);
int mulib_stockledger_post(mulib_stockledger_ledger *l,mulib_stockledger_move m);
```

Define `MULIB_IMPL_STOCKLEDGER` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
