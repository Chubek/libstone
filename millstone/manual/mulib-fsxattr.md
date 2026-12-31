# mulib-fsxattr

Check a bounded extended-attribute set for namespace and duplicate names.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_fsxattr(const char *const *names,const size_t *lengths,size_t n,size_t max_total);
```
