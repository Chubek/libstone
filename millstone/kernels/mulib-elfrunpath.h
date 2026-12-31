/* Extract DT_RUNPATH using PT_DYNAMIC and PT_LOAD mappings.
 * See manual/mulib-elfrunpath.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ELFRUNPATH_H
#define MULIB_ELFRUNPATH_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfrunpath(const unsigned char *p,size_t n,size_t ordinal,mulib_distro_view *out) {
return mulib_distro_elf_dynstr(p,n,29,ordinal,out);
}
#ifdef __cplusplus
}
#endif
#endif
