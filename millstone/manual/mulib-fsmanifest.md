# mulib-fsmanifest

Validate FSIR tree and sum regular-file payload bytes.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_fsmanifest(const mulib_fstree_node *a,size_t n,uint64_t *total);
```
