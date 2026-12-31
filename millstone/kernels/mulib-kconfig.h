/* Read CONFIG_FOO=y/m/n or '# CONFIG_FOO is not set' lines.
 * See manual/mulib-kconfig.md. C11, caller-owned buffers.
 */
#ifndef MULIB_KCONFIG_H
#define MULIB_KCONFIG_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_kconfig(const char *s,size_t n,const char *name,int *value) {
if(!s||!name||!value)return 0;size_t k=strlen(name);for(size_t i=0;i<n;){size_t j=i;while(j<n&&s[j]!='\n')j++;size_t z=j-i;if(z==k+2&&!memcmp(s+i,name,k)&&s[i+k]=='='){char c=s[i+k+1];if(c=='y'||c=='m'||c=='n'){*value=c=='y'?2:c=='m'?1:0;return 1;}}if(z==k+13&&!memcmp(s+i,"# ",2)&&!memcmp(s+i+2,name,k)&&!memcmp(s+i+2+k," is not set",11)){*value=0;return 1;}i=j+(j<n);}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
