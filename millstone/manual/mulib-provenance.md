# mulib-provenance

Compute descendant reachability in a caller-indexed custody graph.

O(VE) worst case; cycles terminate. Caller maps stable identities to dense indices.

## API

```c
typedef struct {size_t parent,child;} mulib_provenance_edge;
int mulib_provenance_descendants(const mulib_provenance_edge *e,size_t m,size_t nodes,size_t start,uint8_t *marked);
```

Define `MULIB_IMPL_PROVENANCE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
