/** @file mulib-diff3.h
 * @brief Three-way byte-buffer merge using common-prefix/suffix change regions. Overlapping edits produce conflict markers.
 * Define MULIB_IMPL_DIFF3 and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_DIFF3_H
#define MULIB_DIFF3_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Handles one contiguous edit per side. 1 clean, 2 conflict, 0 failure. */
int mulib_diff3_merge(const void *,size_t,const void *,size_t,const void *,size_t,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DIFF3) && !defined(MULIB_DIFF3_IMPLEMENTED)
#define MULIB_DIFF3_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
typedef struct {size_t start,end,repl_start,repl_end;} mulib_diff3_edit_;
static mulib_diff3_edit_ mulib_diff3_change_(const unsigned char *b,size_t bn,const unsigned char *s,size_t n){
    size_t pre=0,suf=0;while(pre<bn&&pre<n&&b[pre]==s[pre])pre++;
    while(suf<bn-pre&&suf<n-pre&&b[bn-1-suf]==s[n-1-suf])suf++;
    mulib_diff3_edit_ e={pre,bn-suf,pre,n-suf};return e;
}
int mulib_diff3_merge(const void *base,size_t bn,const void *ours,size_t on,const void *theirs,size_t tn,mulib_buffer_t *out){
    const unsigned char *b=base,*o=ours,*t=theirs;mulib_buffer_t tmp={0};int ok,result=1;
    if(!out||(!b&&bn)||(!o&&on)||(!t&&tn))return 0;
    if(!b)b=(const unsigned char *)"";
    if(!o)o=(const unsigned char *)"";
    if(!t)t=(const unsigned char *)"";
    if(on==tn&&!memcmp(o,t,on))return mulib_buffer_append(out,o,on);
    if(bn==on&&!memcmp(b,o,bn))return mulib_buffer_append(out,t,tn);
    if(bn==tn&&!memcmp(b,t,bn))return mulib_buffer_append(out,o,on);
    mulib_diff3_edit_ x=mulib_diff3_change_(b,bn,o,on),y=mulib_diff3_change_(b,bn,t,tn);
    if(y.start<x.start){mulib_diff3_edit_ z=x;x=y;y=z;const unsigned char *p=o;o=t;t=p;}
    if(x.end<=y.start&&x.start!=y.start)ok=mulib_buffer_append(&tmp,b,x.start)&&mulib_buffer_append(&tmp,o+x.repl_start,x.repl_end-x.repl_start)&&mulib_buffer_append(&tmp,b+x.end,y.start-x.end)&&mulib_buffer_append(&tmp,t+y.repl_start,y.repl_end-y.repl_start)&&mulib_buffer_append(&tmp,b+y.end,bn-y.end);
    else {result=2;ok=mv_append(&tmp,"<<<<<<< ours\n")&&mulib_buffer_append(&tmp,ours,on)&&mv_append(&tmp,"\n||||||| base\n")&&mulib_buffer_append(&tmp,base,bn)&&mv_append(&tmp,"\n=======\n")&&mulib_buffer_append(&tmp,theirs,tn)&&mv_append(&tmp,"\n>>>>>>> theirs\n");}
    return mv_finish(out,&tmp,ok)?result:0;
}
#endif
