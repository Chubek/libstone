# mulib-patchapply

Apply a context-checked contiguous replacement hunk.

Exact hunk application primitive; no unified diff file parser or offsets search.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_patchapply(const unsigned char *src,size_t n,size_t off,const unsigned char *removed,size_t nr,const unsigned char *added,size_t na,unsigned char *out,size_t cap,size_t *used);
```
