/* Find key=value in Linux command-line whitespace tokens, supporting quoted values.
 * See manual/mulib-kcmdline.md. C11, caller-owned buffers.
 */
#ifndef MULIB_KCMDLINE_H
#define MULIB_KCMDLINE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_kcmdline(const char *s,const char *key,mulib_distro_view *out) {
if(!s||!key||!out)return 0;size_t k=strlen(key);while(*s){while(*s==' '||*s=='\t')s++;if(!*s)break;const char *p=s;int quote=0;while(*s&&(quote||(*s!=' '&&*s!='\t'))){if(*s=='"')quote=!quote;s++;}if(quote)return 0;size_t len=(size_t)(s-p);if(len>k&&!memcmp(p,key,k)&&p[k]=='='){p+=k+1;len-=k+1;if(len>=2&&p[0]=='"'&&p[len-1]=='"'){p++;len-=2;}out->p=(const unsigned char*)p;out->n=len;return 1;}}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
