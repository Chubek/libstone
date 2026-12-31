/* Compare ELF class, byte order and machine compatibility.
 * See manual/mulib-elfabi.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ELFABI_H
#define MULIB_ELFABI_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfabi(const unsigned char *a,size_t na,const unsigned char *b,size_t nb) {
mulib_distro_elf x,y;return mulib_distro_elf_open(a,na,&x)&&mulib_distro_elf_open(b,nb,&y)&&x.cls==y.cls&&x.le==y.le&&mulib_distro_elf_read(&x,a+18,2)==mulib_distro_elf_read(&y,b+18,2);
}
#ifdef __cplusplus
}
#endif
#endif
