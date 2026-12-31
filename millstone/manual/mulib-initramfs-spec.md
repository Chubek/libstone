# mulib-initramfs-spec

Check a filesystem recipe for executable regular init and valid ancestry.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_initramfs_spec(const mulib_fstree_node *nodes,size_t n);
```
