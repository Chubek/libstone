# mulib-fsmerge

Merge non-conflicting tree layers while retaining base order.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_fsmerge(const mulib_fstree_node *a,size_t na,const mulib_fstree_node *b,size_t nb,mulib_fstree_node *out,size_t cap,size_t *used);
```
