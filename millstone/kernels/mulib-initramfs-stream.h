/* Emit a newc record then use the same callback for subsequent records.
 * See manual/mulib-initramfs-stream.md. C11, caller-owned buffers.
 */
#ifndef MULIB_INITRAMFS_STREAM_H
#define MULIB_INITRAMFS_STREAM_H
#include "detail/mulib-distro-core.h"
#include "mulib-cpio-stream.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_initramfs_stream(mulib_distro_sink sink,void *ctx,const char *name,mulib_cpio_stream_meta meta,const void *data,uint32_t size) {
if(strcmp(name,"TRAILER!!!")&&!mulib_distro_relpath(name))return 0;return mulib_cpio_stream_entry(sink,ctx,name,meta,data,size);
}
#ifdef __cplusplus
}
#endif
#endif
