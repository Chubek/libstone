# mulib-crdt-orset

Observed-remove set with unique add tags and retained tombstones.



## API

```c
typedef struct {uint64_t value,tag;int removed;} mulib_crdt_orset_entry;
int mulib_crdt_orset_merge_entry(mulib_crdt_orset_entry *e,size_t *n,size_t cap,mulib_crdt_orset_entry x);
void mulib_crdt_orset_remove(mulib_crdt_orset_entry *e,size_t n,uint64_t value);
int mulib_crdt_orset_contains(const mulib_crdt_orset_entry *e,size_t n,uint64_t value);
```

Define `MULIB_IMPL_CRDT_ORSET` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
