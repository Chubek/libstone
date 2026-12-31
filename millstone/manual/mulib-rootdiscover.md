# mulib-rootdiscover

Match root=UUID or LABEL selectors to discovered device metadata.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_rootdiscover(const char *selector,const char *const *paths,const char *const *uuid,const char *const *label,size_t n,size_t *out);
```
