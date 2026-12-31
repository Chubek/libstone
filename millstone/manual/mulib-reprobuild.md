# mulib-reprobuild

Compare reproducible build content digests.

Digest calculation and storage are supplied by the existing SHA/content-store APIs.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_reprobuild(const unsigned char expected[32],const unsigned char actual[32]);
```
