# mulib-tsp

Nearest-neighbor tour construction for a dense distance matrix.

Deterministic heuristic, no optimality certificate.

## API

```c

int mulib_tsp_tour(const uint32_t *d,size_t n,size_t start,size_t *order,uint8_t *seen,uint64_t *cost);
```

Define `MULIB_IMPL_TSP` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
