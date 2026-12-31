# mulib-gnutar

Identify GNU long-name and long-link extension payloads.

GNU long-name and long-link records only, not sparse-file extensions.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_gnutar(unsigned type,const void *p,size_t n,mulib_distro_view *out);
```
