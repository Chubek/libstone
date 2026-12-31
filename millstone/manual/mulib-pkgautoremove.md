# mulib-pkgautoremove

Mark package dependency closure to identify orphans.

Edges from consumer to dependency. Dense caller-assigned indices; cycles terminate.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgautoremove(size_t n,const mulib_distro_edge *e,size_t m,const size_t *roots,size_t nr,uint8_t *marked);
```
