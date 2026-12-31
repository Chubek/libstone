# mulib-archive-stream

Bounded callback-based output stream with byte accounting.

Callbacks return 1 only after consuming every byte. A failed sink poisons the stream.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c
typedef struct {mulib_distro_sink write;void *ctx;uint64_t total,limit;int failed;} mulib_archive_stream_stream;
int mulib_archive_stream_write(mulib_archive_stream_stream *s,const void *p,size_t n);
```
