/* Bounded callback-based output stream with byte accounting.
 * See manual/mulib-archive-stream.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ARCHIVE_STREAM_H
#define MULIB_ARCHIVE_STREAM_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {mulib_distro_sink write;void *ctx;uint64_t total,limit;int failed;} mulib_archive_stream_stream;
static inline int mulib_archive_stream_write(mulib_archive_stream_stream *s,const void *p,size_t n){
 if(!s||!s->write||s->failed||(!p&&n)||s->total>s->limit||n>s->limit-s->total)return 0;
 if(n&&!s->write(s->ctx,p,n)){s->failed=1;return 0;}s->total+=n;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
