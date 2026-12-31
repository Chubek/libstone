# mulib-bootstrap-cycle

Identify whether selected bootstrap edges are acyclic after removing explicitly disabled edges.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_bootstrap_cycle(size_t n,const mulib_distro_edge *e,const uint8_t *disabled,size_t m,mulib_distro_edge *scratch,size_t *order,size_t *degree);
```
