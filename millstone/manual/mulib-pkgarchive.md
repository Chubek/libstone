# mulib-pkgarchive

Bounded native SPKG section directory reader and writer.

Native draft format; external signed metadata authenticates the bytes. No implicit decompression.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c
typedef struct {mulib_distro_view metadata,manifest,payload;} mulib_pkgarchive_parts;
int mulib_pkgarchive_open(const void *p,size_t n,mulib_pkgarchive_parts *out);
int mulib_pkgarchive_write(mulib_distro_sink sink,void *ctx,mulib_pkgarchive_parts a);
```
