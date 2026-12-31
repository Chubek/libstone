/* Match Linux modalias wildcard patterns with '*' and '?'.
 * See manual/mulib-modalias.md. C11, caller-owned buffers.
 */
#ifndef MULIB_MODALIAS_H
#define MULIB_MODALIAS_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_modalias(const char *pattern,const char *value) {
if(!pattern||!value)return 0;const char *star=0,*retry=0;while(*value){if(*pattern=='?'||*pattern==*value){pattern++;value++;}else if(*pattern=='*'){star=pattern++;retry=value;}else if(star){pattern=star+1;value=++retry;}else return 0;}while(*pattern=='*')pattern++;return !*pattern;
}
#ifdef __cplusplus
}
#endif
#endif
