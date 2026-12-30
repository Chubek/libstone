# mulib-rtpool

Caller-owned fixed-block pool using a free-index stack and live flags.



## API

```c
typedef struct {size_t *free_indices;uint8_t *used;size_t capacity,free_count;} mulib_rtpool_state;
int mulib_rtpool_init(mulib_rtpool_state *s,size_t *indices,uint8_t *used,size_t cap);
int mulib_rtpool_take(mulib_rtpool_state *s,size_t *index);
int mulib_rtpool_release(mulib_rtpool_state *s,size_t i);
```

Define `MULIB_IMPL_RTPOOL` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
