# mulib-sbom

Write one package component as a safe tab-separated inventory entry.

TSV inventory primitive. SPDX/CycloneDX document serialization not implemented.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_sbom(mulib_distro_sink sink,void *ctx,const char *name,const char *version,const char *license);
```
