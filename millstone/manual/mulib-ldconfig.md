# mulib-ldconfig

Choose a library path for a requested SONAME from compatible candidates.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_ldconfig(const char *soname,const char *const *names,const char *const *paths,const uint8_t *compatible,size_t n,size_t *out);
```
