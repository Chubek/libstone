# mulib-fspathsafe

Validate a relative path strictly and join it lexically under a prefix.

Lexical only; never use as a security boundary for host extraction.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_fspathsafe(const char *base,const char *path,char *out,size_t cap);
```
