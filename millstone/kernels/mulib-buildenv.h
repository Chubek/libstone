/* Validate environment variable names and duplicate-free environment entries.
 * See manual/mulib-buildenv.md. C11, caller-owned buffers.
 */
#ifndef MULIB_BUILDENV_H
#define MULIB_BUILDENV_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_buildenv(const char *const *env,size_t n) {
if(!env)return 0;for(size_t i=0;i<n;i++){const char *p=env[i];if(!p||(!isalpha((unsigned char)*p)&&*p!='_'))return 0;size_t len=strcspn(p,"=");if(!p[len])return 0;for(size_t j=0;j<len;j++)if(!isalnum((unsigned char)p[j])&&p[j]!='_')return 0;for(size_t j=0;j<i;j++)if(strcspn(env[j],"=")==len&&!memcmp(p,env[j],len))return 0;}return 1;
}
#ifdef __cplusplus
}
#endif
#endif
