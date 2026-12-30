# mulib-cubepack

Check axis-aligned box placement bounds and overlap.

Placement feasibility primitive; no orientation optimization or placement search.

## API

```c
typedef struct {uint32_t x,y,z,w,h,d;} mulib_cubepack_box;
int mulib_cubepack_fits(const mulib_cubepack_box *placed,size_t n,mulib_cubepack_box b,uint32_t w,uint32_t h,uint32_t d);
```

Define `MULIB_IMPL_CUBEPACK` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
