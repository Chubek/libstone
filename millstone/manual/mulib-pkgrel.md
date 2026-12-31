# mulib-pkgrel

Parse a native package dependency relation NAME [operator VERSION].



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgrel(const char *s,size_t n,mulib_distro_view *name,mulib_distro_view *op,mulib_distro_view *version);
```
