/* Encode expedited SDO download and decode expedited upload replies (1–4 bytes).
 * Define MULIB_IMPL_CANOPEN in exactly one C translation unit.
 * See manual/mulib-canopen.md for scope and ownership.
 */
#ifndef MULIB_CANOPEN_H
#define MULIB_CANOPEN_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_canopen_download(uint16_t index,uint8_t sub,const uint8_t *v,size_t n,uint8_t out[8]);
int mulib_canopen_upload_reply(const uint8_t p[8],uint16_t index,uint8_t sub,uint8_t out[4],size_t *n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CANOPEN) && !defined(MULIB_CANOPEN_IMPLEMENTED)
#define MULIB_CANOPEN_IMPLEMENTED
int mulib_canopen_download(uint16_t index,uint8_t sub,const uint8_t *v,size_t n,uint8_t out[8]){
    if(!v||!out||n<1||n>4)return 0;
    memset(out,0,8);
    out[0]=(uint8_t)(0x23u+(4-n)*4);
    out[1]=(uint8_t)index;
    out[2]=(uint8_t)(index>>8);
    out[3]=sub;
    memcpy(out+4,v,n);
    return 1;
}
int mulib_canopen_upload_reply(const uint8_t p[8],uint16_t index,uint8_t sub,uint8_t out[4],size_t *n){
    if(!p||!out||!n||(p[0]&0xf3)!=0x43||p[1]!=(uint8_t)index||p[2]!=(uint8_t)(index>>8)||p[3]!=sub)return 0;
    *n=4-((p[0]>>2)&3);
    memcpy(out,p+4,*n);
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_CANOPEN_EXT_H
#define MULIB_CANOPEN_EXT_H
#include "detail/mulib-intellimart-core.h"
static inline int mulib_canopen_upload(uint16_t index,uint8_t sub,uint8_t out[8]) {
    if(!out)return 0;
    memset(out,0,8);out[0]=0x40;out[1]=(uint8_t)index;out[2]=(uint8_t)(index>>8);out[3]=sub;return 1;
}
static inline int mulib_canopen_download_ack(const uint8_t p[8],uint16_t index,uint8_t sub) {
    return p&&p[0]==0x60&&p[1]==(uint8_t)index&&p[2]==(uint8_t)(index>>8)&&p[3]==sub;
}
static inline int mulib_canopen_abort(const uint8_t p[8],uint16_t index,uint8_t sub,uint32_t *code) {
    if(!p||!code||p[0]!=0x80||p[1]!=(uint8_t)index||p[2]!=(uint8_t)(index>>8)||p[3]!=sub)return 0;
    *code=(uint32_t)mulib_im_get(p+4,4);return 1;
}
#endif /* MULIB_CANOPEN_EXT_H */
