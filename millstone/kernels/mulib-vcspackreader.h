/** @file mulib-vcspackreader.h
 * @brief Native Git PACK v2/v3 scanner for compressed, OFS_DELTA and REF_DELTA objects, with optional thin-pack base callback.
 * Define MULIB_IMPL_VCSPACKREADER and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSPACKREADER_H
#define MULIB_VCSPACKREADER_H
#include "mulib-vcsdelta.h"
#include "mulib-vcsobject.h"
#include "mulib-zlib.h"
#include "mulib-crc32.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    mulib_vcsoid_t id;
    uint64_t offset;
    uint32_t crc;
    unsigned type;
    const unsigned char *data;
    size_t length;
} mulib_vcspackreader_object;
typedef int (*mulib_vcspackreader_visit_fn)(void *,const mulib_vcspackreader_object *);
typedef int (*mulib_vcspackreader_base_fn)(void *,const mulib_vcsoid_t *,size_t,unsigned *,mulib_buffer_t *);
/* Return 1 only after complete validation. Callbacks borrow object data.
 * max_bytes bounds aggregate inflated and reconstructed object bytes. */
int mulib_vcspackreader_scan(const void *,size_t,unsigned width,size_t max_objects,size_t max_object,size_t max_bytes,mulib_vcspackreader_base_fn,void *,mulib_vcspackreader_visit_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSPACKREADER) && !defined(MULIB_VCSPACKREADER_IMPLEMENTED)
#define MULIB_VCSPACKREADER_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
typedef struct {
    mulib_vcspackreader_object view;
    mulib_buffer_t raw;
    mulib_vcsoid_t base_id;
    uint64_t base_offset;
    unsigned resolved;
} mulib_vcspackreader_item_;
int mulib_vcspackreader_scan(const void *data,size_t n,unsigned w,size_t max_objects,size_t max_object,size_t max_bytes,mulib_vcspackreader_base_fn base,void *base_ctx,mulib_vcspackreader_visit_fn visit,void *ctx){
    const unsigned char *p=data;mulib_vcsoid_t hash;size_t pos=12,end,total=0,resolved=0;int ok=0;
    if(!p||!visit||(w!=20&&w!=32)||n<12+w||memcmp(p,"PACK",4)||(mv_be32(p+4)!=2&&mv_be32(p+4)!=3))return 0;
    end=n-w;if(!mulib_vcsoid_hash(w,p,end,&hash)||memcmp(hash.bytes,p+end,w))return 0;
    size_t count=mv_be32(p+8);if(count>max_objects||count>(end-12)/7||count>SIZE_MAX/sizeof(mulib_vcspackreader_item_))return 0;
    mulib_vcspackreader_item_ *items=calloc(count?count:1,sizeof *items);if(!items)return 0;
    for(size_t i=0;i<count;i++){
        mulib_vcspackreader_item_ *it=items+i;
        if(pos>=end)goto done;
        size_t start=pos;unsigned b=p[pos++],type=(b>>4)&7,shift=4;uint64_t size=b&15;
        if(type<1||type==5)goto done;
        while(b&128){if(pos>=end||shift>=64)goto done;b=p[pos++];if((uint64_t)(b&127)>UINT64_MAX>>shift)goto done;size|=(uint64_t)(b&127)<<shift;shift+=7;}
        if(size>max_object||size>max_bytes-total)goto done;
        it->view.offset=start;it->view.type=type;
        if(type==6){if(pos>=end)goto done;b=p[pos++];uint64_t off=b&127;while(b&128){if(pos>=end||off>=UINT64_MAX>>7)goto done;b=p[pos++];off=((off+1)<<7)|(b&127);}if(!off||off>start-12)goto done;it->base_offset=start-off;}
        if(type==7){if(end-pos<w)goto done;it->base_id.length=w;memcpy(it->base_id.bytes,p+pos,w);pos+=w;}
        size_t used=0;if(!mulib_zlib_decode_prefix(p+pos,end-pos,(size_t)size,&used,&it->raw)||it->raw.length!=size)goto done;
        pos+=used;total+=it->raw.length;it->view.crc=mulib_crc32(p+start,pos-start);
        if(type<=4){if(!mulib_vcsobject_id(w,type,it->raw.data,it->raw.length,&it->view.id))goto done;it->resolved=1;resolved++;}
    }
    if(pos!=end)goto done;
    while(resolved<count){size_t progress=0;
        for(size_t i=0;i<count;i++){
            mulib_vcspackreader_item_ *it=items+i;if(it->resolved)continue;
            mulib_vcspackreader_item_ *parent=NULL;unsigned type=0;mulib_buffer_t external={0},result={0};
            const unsigned char *raw=NULL;size_t len=0;
            for(size_t j=0;j<count;j++){if(items[j].resolved&&((it->view.type==6&&items[j].view.offset==it->base_offset)||(it->view.type==7&&mulib_vcsoid_equal(&items[j].view.id,&it->base_id)))){parent=items+j;break;}}
            if(parent){type=parent->view.type;raw=parent->raw.data;len=parent->raw.length;}
            else if(it->view.type==7&&base&&base(base_ctx,&it->base_id,max_object,&type,&external)){
                mulib_vcsoid_t actual;if(external.length>max_object||!mulib_vcsobject_id(w,type,external.data,external.length,&actual)||!mulib_vcsoid_equal(&actual,&it->base_id)){mulib_buffer_free(&external);goto done;}
                raw=external.data;len=external.length;
            }else{mulib_buffer_free(&external);continue;}
            size_t limit=max_bytes-total;if(limit>max_object)limit=max_object;
            int r=mulib_vcsdelta_apply(raw,len,it->raw.data,it->raw.length,limit,&result);mulib_buffer_free(&external);
            if(!r||!mulib_vcsobject_id(w,type,result.data,result.length,&it->view.id)){mulib_buffer_free(&result);goto done;}
            total+=result.length;mulib_buffer_free(&it->raw);it->raw=result;it->view.type=type;it->resolved=1;resolved++;progress++;
        }if(!progress)goto done;
    }
    for(size_t i=0;i<count;i++){items[i].view.data=items[i].raw.data;items[i].view.length=items[i].raw.length;if(!visit(ctx,&items[i].view))goto done;}
    ok=1;
done:for(size_t i=0;i<count;i++)mulib_buffer_free(&items[i].raw);free(items);return ok;
}
#endif
