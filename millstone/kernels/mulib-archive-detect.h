/* Recognize common archive and compression signatures.
 * See manual/mulib-archive-detect.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ARCHIVE_DETECT_H
#define MULIB_ARCHIVE_DETECT_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_archive_detect(const unsigned char *p,size_t n) {
if(!p)return 0;
 if(n>=6&&(!memcmp(p,"070701",6)||!memcmp(p,"070702",6)||!memcmp(p,"070707",6)))return 1;
 if(n>=2&&p[0]==31&&p[1]==139)return 2;
 if(n>=4&&!memcmp(p,"\x28\xb5\x2f\xfd",4))return 3;
 if(n>=6&&!memcmp(p,"\xfd""7zXZ\0",6))return 4;
 if(n>=8&&!memcmp(p,"!<arch>\n",8))return 5;
 if(n>=262&&!memcmp(p+257,"ustar",5))return 6;
 if(n>=4&&!memcmp(p,"PK\003\004",4))return 7;
 return 0;
}
#ifdef __cplusplus
}
#endif
#endif
