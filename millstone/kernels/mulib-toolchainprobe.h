/* Check compiler probe ELF output architecture against expected class and machine.
 * See manual/mulib-toolchainprobe.md. C11, caller-owned buffers.
 */
#ifndef MULIB_TOOLCHAINPROBE_H
#define MULIB_TOOLCHAINPROBE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_toolchainprobe(const unsigned char *p,size_t n,unsigned bits,unsigned machine) {
if(!p||n<20||memcmp(p,"\177ELF",4)||p[4]!=(bits==64?2:bits==32?1:0)||(p[5]!=1&&p[5]!=2))return 0;return (p[5]==1?mulib_distro_le(p+18,2):mulib_distro_be(p+18,2))==machine;
}
#ifdef __cplusplus
}
#endif
#endif
