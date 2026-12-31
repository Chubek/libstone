/* Validate classic CAN and CAN FD frame metadata and identifier filters.
 * Define MULIB_IMPL_CANBUS in exactly one C translation unit.
 * See manual/mulib-canbus.md for scope and ownership.
 */
#ifndef MULIB_CANBUS_H
#define MULIB_CANBUS_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t id;uint8_t length,extended,fd,remote;uint8_t payload[64];} mulib_canbus_frame;
int mulib_canbus_valid(const mulib_canbus_frame *f);
int mulib_canbus_matches(const mulib_canbus_frame *f,uint32_t id,uint32_t mask,int extended);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CANBUS) && !defined(MULIB_CANBUS_IMPLEMENTED)
#define MULIB_CANBUS_IMPLEMENTED
int mulib_canbus_valid(const mulib_canbus_frame *f){
    if(!f||f->extended>1||f->fd>1||f->remote>1||f->id>(f->extended?0x1fffffffu:0x7ffu)||(f->fd&&f->remote))return 0;
    unsigned n=f->length;
    if(!f->fd)return n<=8;
    return n<=8||n==12||n==16||n==20||n==24||n==32||n==48||n==64;
}
int mulib_canbus_matches(const mulib_canbus_frame *f,uint32_t id,uint32_t mask,int extended){
    uint32_t max=extended?0x1fffffffu:0x7ffu;
    return (extended==0||extended==1)&&id<=max&&mask<=max&&mulib_canbus_valid(f)&&f->extended==extended&&(f->id&mask)==(id&mask);
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_CANBUS_EXT_H
#define MULIB_CANBUS_EXT_H
#include "detail/mulib-intellimart-core.h"
static inline int mulib_canbus_dlc_length(unsigned dlc,int fd,unsigned *length) {
    static const uint8_t sizes[16]={0,1,2,3,4,5,6,7,8,12,16,20,24,32,48,64};
    if(!length||dlc>15||(fd!=0&&fd!=1))return 0;
    *length=fd?sizes[dlc]:dlc>8?8:dlc;return 1;
}
static inline int mulib_canbus_length_dlc(unsigned length,int fd,unsigned *dlc) {
    if(!dlc)return 0;
    for(unsigned i=0;i<16;i++){unsigned n;if(mulib_canbus_dlc_length(i,fd,&n)&&n==length){*dlc=i;return 1;}}
    return 0;
}
#endif /* MULIB_CANBUS_EXT_H */
