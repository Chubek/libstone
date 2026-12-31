# mulib-fsnormalize

Normalize tree metadata to a supplied reproducible owner and epoch.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_fsnormalize(mulib_fstree_node *nodes,size_t n,uint32_t uid,uint32_t gid,uint64_t epoch);
```
