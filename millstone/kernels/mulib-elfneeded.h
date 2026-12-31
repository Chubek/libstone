/* Extract indexed DT_NEEDED shared object name using PT_DYNAMIC and PT_LOAD mappings.
 * See manual/mulib-elfneeded.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ELFNEEDED_H
#define MULIB_ELFNEEDED_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfneeded(const unsigned char *p,size_t n,size_t ordinal,mulib_distro_view *out) {
return mulib_distro_elf_dynstr(p,n,1,ordinal,out);
}
#ifdef __cplusplus
}
#endif
#endif
