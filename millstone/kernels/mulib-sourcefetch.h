/* Validate an HTTPS source descriptor and expected object size.
 * See manual/mulib-sourcefetch.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SOURCEFETCH_H
#define MULIB_SOURCEFETCH_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_sourcefetch(const char *uri,uint64_t size,const unsigned char digest[32]) {
if(!uri||strncmp(uri,"https://",8)||!uri[8]||uri[8]=='/'||!size||!digest)return 0;for(const char *p=uri+8;*p;p++)if((unsigned char)*p<=32||*p=='@'||*p=='#')return 0;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
