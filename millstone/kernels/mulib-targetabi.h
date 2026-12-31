/* Map common architecture names to pointer widths and ELF machine IDs.
 * See manual/mulib-targetabi.md. C11, caller-owned buffers.
 */
#ifndef MULIB_TARGETABI_H
#define MULIB_TARGETABI_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_targetabi(const char *arch,unsigned *bits,unsigned *machine) {
if(!arch||!bits||!machine)return 0;if(!strcmp(arch,"x86_64")){*bits=64;*machine=62;}else if(!strcmp(arch,"i686")||!strcmp(arch,"i386")){*bits=32;*machine=3;}else if(!strcmp(arch,"aarch64")){*bits=64;*machine=183;}else if(!strcmp(arch,"riscv64")){*bits=64;*machine=243;}else return 0;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
