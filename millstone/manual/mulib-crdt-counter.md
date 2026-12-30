# mulib-crdt-counter

Merge fixed-membership positive/negative counters.



## API

```c
typedef struct {uint64_t p,n;} mulib_crdt_counter_component;
int mulib_crdt_counter_add(mulib_crdt_counter_component *a,size_t n,size_t member,int64_t delta);
void mulib_crdt_counter_merge(mulib_crdt_counter_component *a,const mulib_crdt_counter_component *b,size_t n);
int mulib_crdt_counter_value(const mulib_crdt_counter_component *a,size_t n,int64_t *out);
```

Define `MULIB_IMPL_CRDT_COUNTER` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
