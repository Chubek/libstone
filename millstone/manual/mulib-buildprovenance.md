# mulib-buildprovenance

Serialize ordered 32-byte input digests into a provenance sink.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_buildprovenance(mulib_distro_sink sink,void *ctx,const unsigned char *digests,size_t n);
```
