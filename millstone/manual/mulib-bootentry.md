# mulib-bootentry

Render a Boot Loader Specification type-1 entry with basic line safety.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_bootentry(const char *title,const char *linux_path,const char *initrd,const char *options,char *out,size_t cap);
```
