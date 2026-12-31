# mulib-cpio-stream

Stream Linux newc records, including device metadata and zero padding.

Emit directories first. For trailer emit TRAILER!!! with nlink=1 and zero size. Sink can write directly to a file or compressor. This record encoder does not walk a filesystem.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c
typedef struct {uint32_t ino,mode,uid,gid,nlink,mtime,devmajor,devminor,rdevmajor,rdevminor;} mulib_cpio_stream_meta;
int mulib_cpio_stream_entry(mulib_distro_sink sink,void *ctx,const char *name,mulib_cpio_stream_meta m,const void *data,uint32_t size);
```
