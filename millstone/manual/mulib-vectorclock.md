# mulib-vectorclock

Compare, merge and increment vector clocks with fixed member indices.

Compare/merge require valid arrays of n entries and the same membership epoch.

## API

```c
typedef enum {mulib_vectorclock_EQUAL,mulib_vectorclock_BEFORE,mulib_vectorclock_AFTER,mulib_vectorclock_CONCURRENT} mulib_vectorclock_order;
mulib_vectorclock_order mulib_vectorclock_compare(const uint64_t *a,const uint64_t *b,size_t n);
void mulib_vectorclock_merge(uint64_t *a,const uint64_t *b,size_t n);
int mulib_vectorclock_tick(uint64_t *a,size_t n,size_t i);
```

Define `MULIB_IMPL_VECTORCLOCK` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
