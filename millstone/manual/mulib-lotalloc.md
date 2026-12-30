# mulib-lotalloc

Allocate from ordered lots without partially modifying quantities on insufficient stock.



## API

```c
typedef struct {uint64_t lot,available;} mulib_lotalloc_lot;
int mulib_lotalloc_plan(const mulib_lotalloc_lot *lots,size_t n,uint64_t want,uint64_t *out);
```

Define `MULIB_IMPL_LOTALLOC` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
