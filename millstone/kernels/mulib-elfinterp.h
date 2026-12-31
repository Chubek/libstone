/* Extract PT_INTERP from ELF32/ELF64 in either byte order.
 * See manual/mulib-elfinterp.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ELFINTERP_H
#define MULIB_ELFINTERP_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfinterp(const unsigned char *p,size_t n,mulib_distro_view *out) {
mulib_distro_elf e;if(!out||!mulib_distro_elf_open(p,n,&e))return 0;for(size_t i=0;i<e.phnum;i++){uint64_t t,o,v,z;if(!mulib_distro_elf_ph(&e,i,&t,&o,&v,&z))return 0;if(t==3){if(z<2||p[o+z-1]||memchr(p+o,0,(size_t)z-1))return 0;out->p=p+o;out->n=(size_t)z-1;return 1;}}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
