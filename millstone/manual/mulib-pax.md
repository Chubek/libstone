# mulib-pax

Read one length-prefixed POSIX PAX key/value record.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pax(const char *p,size_t n,size_t *used,mulib_distro_view *key,mulib_distro_view *value);
```
