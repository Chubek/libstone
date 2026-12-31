/* Classify FAT boot sector from BPB cluster count and layout.
 * See manual/mulib-fat12.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FAT12_H
#define MULIB_FAT12_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fat12(const unsigned char *p,size_t n,uint64_t *clusters) {
if(!p||n<512||!clusters||p[510]!=0x55||p[511]!=0xaa)return 0;uint64_t sector=mulib_distro_le(p+11,2),spc=p[13],reserved=mulib_distro_le(p+14,2),fats=p[16],root=mulib_distro_le(p+17,2),total=mulib_distro_le(p+19,2),sz=mulib_distro_le(p+22,2);
 if(!total)total=mulib_distro_le(p+32,4);if(!sz)sz=mulib_distro_le(p+36,4);if(sector<512||sector>4096||(sector&(sector-1))||!spc||(spc&(spc-1))||!reserved||!fats||!sz)return 0;
 uint64_t overhead=reserved+fats*sz+(root*32+sector-1)/sector;if(overhead>=total)return 0;uint64_t c=(total-overhead)/spc;unsigned kind=c<4085?12:c<65525?16:32;if(kind!=12)return 0;*clusters=c;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
