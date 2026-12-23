/** @file mulib-vcspatch.h
 * @brief Parse Git extended patch headers; text hunk application uses mulib-unidiff.
 * Define MULIB_IMPL_VCSPATCH and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSPATCH_H
#define MULIB_VCSPATCH_H
#include "mulib-buffer.h"
#include "mulib-unidiff.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_vcspatch_header_fn)(void *,const char *key,const char *value,size_t);
int mulib_vcspatch_headers(const void *,size_t,mulib_vcspatch_header_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSPATCH) && !defined(MULIB_VCSPATCH_IMPLEMENTED)
#define MULIB_VCSPATCH_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
int mulib_vcspatch_headers(const void *data,size_t n,mulib_vcspatch_header_fn visit,void *ctx){
    const char *p=data;if((!p&&n)||!visit)return 0;
    static const char *keys[]={"diff --git ","old mode ","new mode ","deleted file mode ","new file mode ","copy from ","copy to ","rename from ","rename to ","similarity index ","dissimilarity index ","index ","--- ","+++ ","GIT binary patch","Binary files "};
    size_t pos=0;int hunk=0;
    while(pos<n){const char *s=p+pos,*q=memchr(s,'\n',n-pos);size_t k=q?(size_t)(q-s):n-pos;pos+=k+(q!=NULL);
        if(k>=11&&!memcmp(s,"diff --git ",11))hunk=0;
        if(k>=2&&!memcmp(s,"@@",2)){hunk=1;continue;}
        if(hunk)continue;
        for(size_t i=0;i<sizeof keys/sizeof *keys;i++){size_t z=strlen(keys[i]);if(k>=z&&!memcmp(s,keys[i],z)){if(!visit(ctx,keys[i],s+z,k-z))return 0;break;}}
    }return 1;
}
#endif
