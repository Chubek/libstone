# mulib-ext4

Native writing: `mulib_ext4_write(nodes, count, image, capacity, &written, uuid)`.
A NULL image measures required capacity. The writer emits a 4 KiB, single-block-group extent-based image with filetype directory entries, bitmaps, group descriptor, and 128-byte inodes. Supports regular files, nested directories, and symlinks, with UID/GID and timestamps. No journal, checksums, hard-link aliases, extended attributes, or multi-group layout. Directories fit one block; maximum 127 non-root entries and 32768 blocks. Buffer must not overlap input. The original magic check remains a probe.

Format reference: https://docs.kernel.org/filesystems/ext4/

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_ext4(const unsigned char *p,size_t n);
```
