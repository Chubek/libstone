/* Render a Boot Loader Specification type-1 entry with basic line safety.
 * See manual/mulib-bootentry.md. C11, caller-owned buffers.
 */
#ifndef MULIB_BOOTENTRY_H
#define MULIB_BOOTENTRY_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_bootentry(const char *title,const char *linux_path,const char *initrd,const char *options,char *out,size_t cap) {
if(!title||!linux_path||!initrd||!options||!out||!cap||linux_path[0]!='/'||initrd[0]!='/'||strpbrk(title,"\r\n")||strpbrk(linux_path,"\r\n")||strpbrk(initrd,"\r\n")||strpbrk(options,"\r\n"))return 0;
 int n=snprintf(out,cap,"title %s\nlinux %s\ninitrd %s\noptions %s\n",title,linux_path,initrd,options);return n>=0&&(size_t)n<cap;
}
#ifdef __cplusplus
}
#endif
#endif
