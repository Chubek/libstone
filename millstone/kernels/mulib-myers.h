/** @file mulib-myers.h
 * @brief Myers shortest edit script on uint64 tokens, bounded trace memory.
 * Define MULIB_IMPL_MYERS and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_MYERS_H
#define MULIB_MYERS_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum mulib_myers_op { MULIB_MYERS_EQUAL=0,MULIB_MYERS_DELETE=1,MULIB_MYERS_INSERT=2 };
typedef int (*mulib_myers_visit_fn)(void *,unsigned,size_t,size_t);
int mulib_myers_diff(const uint64_t *,size_t,const uint64_t *,size_t,size_t max_cells,mulib_myers_visit_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_MYERS) && !defined(MULIB_MYERS_IMPLEMENTED)
#define MULIB_MYERS_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
int mulib_myers_diff(const uint64_t *a,size_t n,const uint64_t *b,size_t m,size_t max_cells,mulib_myers_visit_fn visit,void *ctx){
    if((!a&&n)||(!b&&m)||!visit||n>SIZE_MAX-m||n+m>(size_t)(PTRDIFF_MAX-3)/2)return 0;
    size_t max=n+m,width=2*max+3,off=max+1;
    if(width>max_cells||width>SIZE_MAX/sizeof(ptrdiff_t)||max+1>SIZE_MAX/sizeof(ptrdiff_t *))return 0;
    ptrdiff_t *v=calloc(width,sizeof *v),**trace=calloc(max+1,sizeof *trace);unsigned char *ops=malloc(max?max:1);
    size_t d=0,kcount=0,allocated=0;int found=0,ok=0;
    if(!v||!trace||!ops)goto done;
    for(d=0;d<=max;d++){
        if(d+1>max_cells/width)goto done;
        trace[d]=malloc(width*sizeof *v);if(!trace[d])goto done;
        memcpy(trace[d],v,width*sizeof *v);allocated++;
        ptrdiff_t dd=(ptrdiff_t)d;
        for(ptrdiff_t k=-dd;k<=dd;k+=2){
            size_t idx=(size_t)((ptrdiff_t)off+k);
            ptrdiff_t x=k==-dd||(k!=dd&&v[idx-1]<v[idx+1])?v[idx+1]:v[idx-1]+1,y=x-k;
            while(x<(ptrdiff_t)n&&y<(ptrdiff_t)m&&a[x]==b[y]){x++;y++;}
            v[idx]=x;if(x==(ptrdiff_t)n&&y==(ptrdiff_t)m){found=1;break;}
        }if(found)break;
    }
    if(!found)goto done;
    ptrdiff_t x=(ptrdiff_t)n,y=(ptrdiff_t)m;
    while(d){ptrdiff_t k=x-y,dd=(ptrdiff_t)d;ptrdiff_t *prev=trace[d];size_t idx=(size_t)((ptrdiff_t)off+k);
        ptrdiff_t pk=k==-dd||(k!=dd&&prev[idx-1]<prev[idx+1])?k+1:k-1;
        ptrdiff_t px=prev[(size_t)((ptrdiff_t)off+pk)],py=px-pk;
        while(x>px&&y>py){ops[kcount++]=MULIB_MYERS_EQUAL;x--;y--;}
        if(x==px){ops[kcount++]=MULIB_MYERS_INSERT;y--;}else{ops[kcount++]=MULIB_MYERS_DELETE;x--;}
        d--;
    }
    while(x>0&&y>0){ops[kcount++]=MULIB_MYERS_EQUAL;x--;y--;}
    size_t i=0,j=0;while(kcount){unsigned op=ops[--kcount];if(!visit(ctx,op,i,j))goto done;if(op!=MULIB_MYERS_INSERT)i++;if(op!=MULIB_MYERS_DELETE)j++;}ok=1;
done:for(size_t z=0;z<allocated;z++)free(trace[z]);free(trace);free(v);free(ops);return ok;
}
#endif
