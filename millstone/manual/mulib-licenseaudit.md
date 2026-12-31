# mulib-licenseaudit

Find first license missing from a supplied license allowlist.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_licenseaudit(const char *const *licenses,size_t n,const char *const *allowed,size_t m,size_t *bad);
```
