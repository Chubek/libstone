/* Extract DT_SONAME using PT_DYNAMIC and PT_LOAD mappings.
 * See manual/mulib-elfsoname.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ELFSONAME_H
#define MULIB_ELFSONAME_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfsoname(const unsigned char *p,size_t n,size_t ordinal,mulib_distro_view *out) {
return mulib_distro_elf_dynstr(p,n,14,ordinal,out);
}
#ifdef __cplusplus
}
#endif
#endif
