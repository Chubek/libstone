# mulib-vrptw

Evaluate arrivals, waiting and service in a fixed route with time windows.

Feasibility of supplied route; inclusive arrival deadline.

## API

```c
typedef struct {uint64_t earliest,latest,service,travel;} mulib_vrptw_stop;
int mulib_vrptw_schedule(const mulib_vrptw_stop *s,size_t n,uint64_t start,uint64_t *arrival,uint64_t *finish);
```

Define `MULIB_IMPL_VRPTW` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
