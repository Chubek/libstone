/* Encode ASCII filenames as big-endian UCS-2 code units.
 * See manual/mulib-joliet.md. C11, caller-owned buffers.
 */
#ifndef MULIB_JOLIET_H
#define MULIB_JOLIET_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_joliet(const char *name,size_t n,unsigned char *out,size_t cap,size_t *used) {
if(!name||!out||!used||n>64||n>cap/2)return 0;for(size_t i=0;i<n;i++)if((unsigned char)name[i]<32||(unsigned char)name[i]>126||name[i]=='/')return 0;for(size_t i=0;i<n;i++){out[i*2]=0;out[i*2+1]=(unsigned char)name[i];}*used=n*2;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
