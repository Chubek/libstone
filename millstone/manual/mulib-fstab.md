# mulib-fstab

Parse one fstab line into six whitespace-separated fields.

Escaped fields are returned verbatim; decoding and defaults are external.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_fstab(const char *s,size_t n,mulib_distro_view fields[6]);
```
