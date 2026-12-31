# mulib-pkgconfigmerge

Resolve a three-way whole-file merge by comparing content digests.

1 incoming, 2 local, 3 conflict. Whole-file resolution; no line merge.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgconfigmerge(const unsigned char base[32],const unsigned char local[32],const unsigned char incoming[32]);
```
