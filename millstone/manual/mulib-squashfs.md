# mulib-squashfs

Native writing: `mulib_squashfs_write(nodes, count, image, capacity, &written)`.
Writes uncompressed 4 KiB data blocks and uncompressed metadata, basic file/directory/symlink inodes, sorted directory entries, and UID/GID lookup table. This bounded profile uses one 8 KiB inode metadata block and one 8 KiB directory metadata block. No fragments, compression, xattrs, hard-link aliases or export table. NULL image measures required capacity. Buffer must not overlap input. The original magic check remains a probe.

Format references: https://docs.kernel.org/filesystems/squashfs.html and https://github.com/AgentD/squashfs-tools-ng/blob/master/doc/format.adoc

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_squashfs(const unsigned char *p,size_t n);
```
