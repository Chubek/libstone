# mulib-servicegraph

Order service prerequisites using deterministic topological sorting.

Edges point from prerequisite to dependent. Cycles reject; no implicit cycle breaking.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_servicegraph(size_t n,const mulib_distro_edge *e,size_t m,size_t *order,size_t *scratch);
```
