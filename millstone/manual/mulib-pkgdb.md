# mulib-pkgdb

Bounded installed-package record table with version replacement.

Caller persists records atomically. No disk database backend.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c
typedef struct {uint64_t id,version;int installed;} mulib_pkgdb_entry;
int mulib_pkgdb_set(mulib_pkgdb_entry *a,size_t *n,size_t cap,mulib_pkgdb_entry x);
```
