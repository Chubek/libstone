/** @file mulib-vcsrename.h
 * @brief Bounded greedy rename candidate pairing based on byte similarity.
 * Define MULIB_IMPL_VCSRENAME and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSRENAME_H
#define MULIB_VCSRENAME_H
#include "mulib-similarity.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const char *path;const void *data;size_t length; } mulib_vcsrename_file;
typedef int (*mulib_vcsrename_fn)(void *,size_t old_index,size_t new_index,unsigned score);
int mulib_vcsrename_detect(const mulib_vcsrename_file *,size_t,const mulib_vcsrename_file *,size_t,unsigned,size_t,mulib_vcsrename_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSRENAME) && !defined(MULIB_VCSRENAME_IMPLEMENTED)
#define MULIB_VCSRENAME_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
int mulib_vcsrename_detect(const mulib_vcsrename_file *a,size_t n,const mulib_vcsrename_file *b,size_t m,unsigned threshold,size_t budget,mulib_vcsrename_fn visit,void *ctx){
    if((!a&&n)||(!b&&m)||!visit||threshold>10000)return 0;
    unsigned char *used_a=calloc(n?n:1,1),*used_b=calloc(m?m:1,1);int ok=0;
    if(!used_a||!used_b)goto done;
    for(;;){unsigned best=0;size_t ai=n,bi=m;for(size_t i=0;i<n;i++)if(!used_a[i])for(size_t j=0;j<m;j++)if(!used_b[j]){if(!budget)goto done;budget--;unsigned v=mulib_similarity_bytes(a[i].data,a[i].length,b[j].data,b[j].length);if(v>=threshold&&(ai==n||v>best)){ai=i;bi=j;best=v;}}
        if(ai==n)break;
        used_a[ai]=used_b[bi]=1;if(!visit(ctx,ai,bi,best))goto done;
    }ok=1;
done:free(used_a);free(used_b);return ok;
}
#endif
