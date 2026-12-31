# mulib-initramfs-stream

Emit a newc record then use the same callback for subsequent records.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_initramfs_stream(mulib_distro_sink sink,void *ctx,const char *name,mulib_cpio_stream_meta meta,const void *data,uint32_t size);
```
