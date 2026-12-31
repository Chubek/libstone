/* Extract an interpreter and optional single argument from a script first line.
 * See manual/mulib-shebang.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SHEBANG_H
#define MULIB_SHEBANG_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_shebang(const unsigned char *p,size_t n,mulib_distro_view *interp,mulib_distro_view *arg) {
if(!p||n<3||p[0]!='#'||p[1]!='!'||!interp||!arg)return 0;size_t i=2;while(i<n&&(p[i]==' '||p[i]=='\t'))i++;size_t j=i;while(j<n&&p[j]!=' '&&p[j]!='\t'&&p[j]!='\n'&&p[j])j++;if(i==j||p[i]!='/')return 0;interp->p=p+i;interp->n=j-i;while(j<n&&(p[j]==' '||p[j]=='\t'))j++;i=j;while(j<n&&p[j]!='\n'&&p[j])j++;arg->p=p+i;arg->n=j-i;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
