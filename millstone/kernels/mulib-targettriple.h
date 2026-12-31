/* Split target triple into architecture, vendor and remaining OS/ABI components.
 * See manual/mulib-targettriple.md. C11, caller-owned buffers.
 */
#ifndef MULIB_TARGETTRIPLE_H
#define MULIB_TARGETTRIPLE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_targettriple(const char *triple,mulib_distro_view fields[3]) {
if(!triple||!fields)return 0;const char *a=strchr(triple,'-');if(!a||a==triple)return 0;const char *b=strchr(a+1,'-');if(!b||b==a+1||!b[1])return 0;fields[0].p=(const unsigned char*)triple;fields[0].n=(size_t)(a-triple);fields[1].p=(const unsigned char*)a+1;fields[1].n=(size_t)(b-a-1);fields[2].p=(const unsigned char*)b+1;fields[2].n=strlen(b+1);return 1;
}
#ifdef __cplusplus
}
#endif
#endif
