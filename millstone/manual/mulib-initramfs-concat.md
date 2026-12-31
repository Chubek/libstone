# mulib-initramfs-concat

Concatenate prevalidated archive members with four-byte zero alignment.

Does not discover compressed-member boundaries; members must already be validated.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_initramfs_concat(mulib_distro_sink sink,void *ctx,const mulib_distro_view *members,size_t n);
```
