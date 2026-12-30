# mulib-mincostflow

Minimum-cost augmenting flow on bounded residual graphs using Bellman-Ford.

One augmentation per call. Reject reachable negative cycles; reverse arcs must be paired. Repeat until demand or no path.

## API

```c
typedef struct {size_t from,to,reverse;uint32_t cap;int32_t cost;} mulib_mincostflow_edge;
int mulib_mincostflow_augment(mulib_mincostflow_edge *e,size_t m,size_t n,size_t source,size_t sink,uint32_t limit,int64_t *dist,size_t *prev,uint32_t *sent,int64_t *cost);
```

Define `MULIB_IMPL_MINCOSTFLOW` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
