/* Construct a cross-tool executable basename with validated prefix and tool.
 * See manual/mulib-toolchain.md. C11, caller-owned buffers.
 */
#ifndef MULIB_TOOLCHAIN_H
#define MULIB_TOOLCHAIN_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_toolchain(const char *prefix,const char *tool,char *out,size_t cap) {
if(!prefix||!tool||!*tool||!out||strchr(prefix,'/')||strchr(tool,'/'))return 0;size_t a=strlen(prefix),b=strlen(tool);if(a>=cap||b>=cap-a)return 0;memcpy(out,prefix,a);memcpy(out+a,tool,b+1);return 1;
}
#ifdef __cplusplus
}
#endif
#endif
