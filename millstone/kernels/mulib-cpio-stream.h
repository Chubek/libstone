/* Stream Linux newc records, including device metadata and zero padding.
 * See manual/mulib-cpio-stream.md. C11, caller-owned buffers.
 */
#ifndef MULIB_CPIO_STREAM_H
#define MULIB_CPIO_STREAM_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t ino,mode,uid,gid,nlink,mtime,devmajor,devminor,rdevmajor,rdevminor;} mulib_cpio_stream_meta;
static inline int mulib_cpio_stream_entry(mulib_distro_sink sink,void *ctx,const char *name,mulib_cpio_stream_meta m,const void *data,uint32_t size){
 if(!sink||!name||(!data&&size)||!m.nlink)return 0;
 size_t len=strlen(name);if(!len||len>=UINT32_MAX||len>SIZE_MAX-111)return 0;
 char h[111];int wrote=snprintf(h,sizeof h,"070701%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x%08x",(unsigned)m.ino,(unsigned)m.mode,(unsigned)m.uid,(unsigned)m.gid,(unsigned)m.nlink,(unsigned)m.mtime,(unsigned)size,(unsigned)m.devmajor,(unsigned)m.devminor,(unsigned)m.rdevmajor,(unsigned)m.rdevminor,(unsigned)(len+1),0u);
 const unsigned char pad[4]={0};size_t a=(4-(111+len)%4)%4,b=(4-size%4)%4;
 return wrote==110&&sink(ctx,h,110)&&sink(ctx,name,len+1)&&(!a||sink(ctx,pad,a))&&(!size||sink(ctx,data,size))&&(!b||sink(ctx,pad,b));
}
#ifdef __cplusplus
}
#endif
#endif
