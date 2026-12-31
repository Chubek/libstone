/* Evaluate required serial boot milestones in order within an observed trace.
 * See manual/mulib-distrotest.md. C11, caller-owned buffers.
 */
#ifndef MULIB_DISTROTEST_H
#define MULIB_DISTROTEST_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_distrotest(const char *trace,const char *const *milestones,size_t n,size_t *matched) {
if(!trace||!milestones||!matched)return 0;*matched=0;for(size_t i=0;i<n;i++){if(!milestones[i]||!*milestones[i])return 0;const char *p=strstr(trace,milestones[i]);if(!p)return 0;trace=p+strlen(milestones[i]);(*matched)++;}return 1;
}
#ifdef __cplusplus
}
#endif
#endif
