/* Read and write MBR primary partition entries with checked LBA bounds.
 * See manual/mulib-mbr.md. C11, caller-owned buffers.
 */
#ifndef MULIB_MBR_H
#define MULIB_MBR_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint8_t flags,type;uint32_t start,count;} mulib_mbr_entry;
static inline int mulib_mbr_read(const unsigned char *p,size_t n,size_t index,mulib_mbr_entry *out){
 if(!p||n<512||index>=4||!out||p[510]!=0x55||p[511]!=0xaa)return 0;const unsigned char *e=p+446+16*index;if(e[0]!=0&&e[0]!=0x80)return 0;out->flags=e[0];out->type=e[4];out->start=(uint32_t)mulib_distro_le(e+8,4);out->count=(uint32_t)mulib_distro_le(e+12,4);return (uint64_t)out->start+out->count<=UINT64_C(0x100000000);
}
static inline int mulib_mbr_write(unsigned char *p,size_t n,size_t index,mulib_mbr_entry e){
 if(!p||n<512||index>=4||(e.flags&&e.flags!=0x80)||(uint64_t)e.start+e.count>UINT64_C(0x100000000))return 0;unsigned char *b=p+446+index*16;memset(b,0,16);b[0]=e.flags;b[4]=e.type;mulib_distro_putle(b+8,e.start,4);mulib_distro_putle(b+12,e.count,4);p[510]=0x55;p[511]=0xaa;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
