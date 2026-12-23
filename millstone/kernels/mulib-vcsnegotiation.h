/** @file mulib-vcsnegotiation.h
 * @brief Construct fetch want/have/deepen/done argument pkt-lines.
 * Define MULIB_IMPL_VCSNEGOTIATION and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSNEGOTIATION_H
#define MULIB_VCSNEGOTIATION_H
#include "mulib-vcsprotocol.h"
#include "mulib-vcsoid.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcsnegotiation_fetch(const mulib_vcsoid_t *,size_t,const mulib_vcsoid_t *,size_t,unsigned depth,int done,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSNEGOTIATION) && !defined(MULIB_VCSNEGOTIATION_IMPLEMENTED)
#define MULIB_VCSNEGOTIATION_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsnegotiation_fetch(const mulib_vcsoid_t *want,size_t wn,const mulib_vcsoid_t *have,size_t hn,unsigned depth,int done,mulib_buffer_t *out){
    mulib_buffer_t b={0};char hex[65],line[80];int ok=0;
    if(!out||(!want&&wn)||(!have&&hn)||!wn)return 0;
    for(size_t t=0;t<2;t++){const mulib_vcsoid_t *ids=t?have:want;size_t n=t?hn:wn;for(size_t i=0;i<n;i++){if(ids[i].length!=want[0].length||!mulib_vcsoid_format(ids+i,hex))goto end;int k=snprintf(line,sizeof line,"%s %s\n",t?"have":"want",hex);if(k<0||(size_t)k>=sizeof line||!mulib_vcsprotocol_packet(0,line,(size_t)k,&b))goto end;}}
    if(depth){int k=snprintf(line,sizeof line,"deepen %u\n",depth);if(k<0||(size_t)k>=sizeof line||!mulib_vcsprotocol_packet(0,line,(size_t)k,&b))goto end;}
    if(done&&!mulib_vcsprotocol_packet(0,"done\n",5,&b))goto end;
    ok=mulib_vcsprotocol_packet(1,NULL,0,&b);
end:return mv_finish(out,&b,ok);
}
#endif
