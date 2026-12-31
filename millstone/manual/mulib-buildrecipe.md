# mulib-buildrecipe

Validate declared build-phase prerequisites and output ownership.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_buildrecipe(const char *const *outputs,size_t n,const mulib_distro_edge *edges,size_t m,size_t *order,size_t *scratch);
```
