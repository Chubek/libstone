# mulib-erofs

Native writing: `mulib_erofs_write(nodes, count, image, capacity, &written, uuid)`.
Uses flat uncompressed data, one 4 KiB directory block per directory, sorted names, extended 64-byte inodes, 32-bit UID/GID, timestamps and symlinks. No compression, xattrs, external devices or hard-link aliases. Maximum 127 non-root entries. NULL image measures required capacity. Buffer must not overlap input. The original magic check remains a probe.

Format reference: https://erofs.docs.kernel.org/en/latest/ondisk/core_ondisk.html

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_erofs(const unsigned char *p,size_t n);
```
