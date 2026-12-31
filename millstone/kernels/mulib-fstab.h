/* Parse one fstab line into six whitespace-separated fields.
 * See manual/mulib-fstab.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSTAB_H
#define MULIB_FSTAB_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fstab(const char *s,size_t n,mulib_distro_view fields[6]) {
if(!s||!fields)return 0;size_t i=0;for(size_t k=0;k<6;k++){while(i<n&&(s[i]==' '||s[i]=='\t'))i++;size_t j=i;while(i<n&&s[i]!=' '&&s[i]!='\t'&&s[i]!='\n'&&s[i]!='#')i++;if(j==i)return 0;fields[k].p=(const unsigned char*)s+j;fields[k].n=i-j;}while(i<n&&(s[i]==' '||s[i]=='\t'))i++;return i==n||s[i]=='#'||s[i]=='\n';
}
#ifdef __cplusplus
}
#endif
#endif
