/* Check GPT header CRC and partition-entry array CRC, including bounds.
 * See manual/mulib-gpt.md. C11, caller-owned buffers.
 */
#ifndef MULIB_GPT_H
#define MULIB_GPT_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_gpt(const unsigned char *header,size_t n,const unsigned char *entries,size_t en) {
if(!header||n<92||!entries||memcmp(header,"EFI PART",8))return 0;uint64_t len=mulib_distro_le(header+12,4),count=mulib_distro_le(header+80,4),esz=mulib_distro_le(header+84,4);
 if(len<92||len>n||len>4096||!count||esz<128||esz%128||count>SIZE_MAX/esz||count*esz!=en)return 0;
 unsigned char tmp[4096];memcpy(tmp,header,(size_t)len);memset(tmp+16,0,4);return mulib_distro_crc32(tmp,(size_t)len)==mulib_distro_le(header+16,4)&&mulib_distro_crc32(entries,en)==mulib_distro_le(header+88,4);
}
#ifdef __cplusplus
}
#endif
#endif
