# mulib-pickpath

Compute Manhattan distance and path length over a grid warehouse route.



## API

```c
typedef struct {int32_t x,y;} mulib_pickpath_point;
uint64_t mulib_pickpath_distance(mulib_pickpath_point a,mulib_pickpath_point b);
int mulib_pickpath_length(const mulib_pickpath_point *p,size_t n,uint64_t *out);
```

Define `MULIB_IMPL_PICKPATH` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
