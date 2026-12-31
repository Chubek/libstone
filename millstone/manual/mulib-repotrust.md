# mulib-repotrust

Check distinct trusted signer IDs against threshold and version freshness.

Verified IDs must come from real signature checks. Threshold primitive, not a complete TUF client.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_repotrust(const uint64_t *trusted,size_t n,const uint64_t *verified,size_t m,size_t threshold,uint64_t version,uint64_t minimum);
```
