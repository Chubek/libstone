/** @file mulib-vcsdelta.h
 * @brief Git pack delta instruction codec (COPY/INSERT), bounded output.
 * Define MULIB_IMPL_VCSDELTA and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSDELTA_H
#define MULIB_VCSDELTA_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcsdelta_apply(const void *base,size_t,const void *delta,size_t,size_t max,mulib_buffer_t *);
int mulib_vcsdelta_encode(const void *base,size_t,const void *target,size_t,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSDELTA) && !defined(MULIB_VCSDELTA_IMPLEMENTED)
#define MULIB_VCSDELTA_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsdelta_apply(const void *base,size_t bn,const void *delta,size_t dn,size_t max,mulib_buffer_t *out) {
    const unsigned char *p=delta,*b=base;size_t pos=0;uint64_t src,dst;mulib_buffer_t tmp={0};int ok=0;
    if(!out||(!b&&bn)||!p||!mv_varint(p,dn,&pos,&src)||src!=bn||!mv_varint(p,dn,&pos,&dst)||dst>max||dst>SIZE_MAX)return 0;
    while(pos<dn){
        unsigned op=p[pos++];size_t off=0,len=0;
        if(op&128){
            for(unsigned i=0;i<4;i++)if(op&(1u<<i)){if(pos==dn)goto done;off|=(size_t)p[pos++]<<(8*i);}
            for(unsigned i=0;i<3;i++)if(op&(16u<<i)){if(pos==dn)goto done;len|=(size_t)p[pos++]<<(8*i);}
            if(!len)len=65536;
            if(off>bn||len>bn-off||len>dst-tmp.length||!mulib_buffer_append(&tmp,b+off,len))goto done;
        }else{
            len=op;if(!len||len>dn-pos||len>dst-tmp.length||!mulib_buffer_append(&tmp,p+pos,len))goto done;pos+=len;
        }
    }
    ok=tmp.length==dst;
done:return mv_finish(out,&tmp,ok);
}
static int mulib_vcsdelta_copy_(mulib_buffer_t *b,size_t off,size_t n) {
    while(n){ if(off>UINT32_MAX)return 0;size_t take=n>0xffffff?0xffffff:n;unsigned op=128;unsigned char arg[7];size_t k=0;
        for(unsigned j=0;j<4;j++)if((off>>(8*j))&255){op|=1u<<j;arg[k++]=(unsigned char)(off>>(8*j));}
        if(take!=65536)for(unsigned j=0;j<3;j++)if((take>>(8*j))&255){op|=16u<<j;arg[k++]=(unsigned char)(take>>(8*j));}
        if(!mv_byte(b,op)||!mulib_buffer_append(b,arg,k))return 0;
        off+=take;n-=take;
    }return 1;
}
int mulib_vcsdelta_encode(const void *base,size_t bn,const void *target,size_t tn,mulib_buffer_t *out) {
    const unsigned char *b=base,*t=target;mulib_buffer_t tmp={0};size_t pre=0,suf=0,pos;int ok=0;
    if(!out||(!b&&bn)||(!t&&tn))return 0;
    while(pre<bn&&pre<tn&&b[pre]==t[pre])pre++;
    while(suf<bn-pre&&suf<tn-pre&&b[bn-1-suf]==t[tn-1-suf])suf++;
    if(bn>UINT32_MAX){pre=0;suf=0;}
    if(!mv_putvar(&tmp,bn)||!mv_putvar(&tmp,tn)||!mulib_vcsdelta_copy_(&tmp,0,pre))goto done;
    for(pos=pre;pos<tn-suf;){size_t k=tn-suf-pos;if(k>127)k=127;if(!mv_byte(&tmp,(unsigned)k)||!mulib_buffer_append(&tmp,t+pos,k))goto done;pos+=k;}
    ok=mulib_vcsdelta_copy_(&tmp,bn-suf,suf);
done:return mv_finish(out,&tmp,ok);
}
#endif
