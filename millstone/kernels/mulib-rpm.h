/* Validate RPM lead and first header framing.
 * See manual/mulib-rpm.md. C11, caller-owned buffers.
 */
#ifndef MULIB_RPM_H
#define MULIB_RPM_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_rpm(const unsigned char *p,size_t n,size_t *next) {
if(!p||!next||n<112||memcmp(p,"\xed\xab\xee\xdb",4)||memcmp(p+96,"\x8e\xad\xe8\x01",4))return 0;
 uint64_t count=mulib_distro_be(p+104,4),len=mulib_distro_be(p+108,4),end=112+16*count+len;if(end>n)return 0;*next=(size_t)end;return 1;
}

typedef struct {const unsigned char *index,*store;size_t count,bytes,end;} mulib_rpm_header;
typedef struct {uint32_t tag,type,count;mulib_distro_view data;} mulib_rpm_tag;
typedef struct {mulib_rpm_header signature,header;mulib_distro_view payload;} mulib_rpm_package;
static inline int mulib_rpm_header_open(const unsigned char *p,size_t n,size_t at,mulib_rpm_header *out){
 if(!p||!out||at>n||n-at<16||memcmp(p+at,"\x8e\xad\xe8\x01",4)||
    memcmp(p+at+4,"\0\0\0\0",4))return 0;
 uint64_t count=mulib_distro_be(p+at+8,4),bytes=mulib_distro_be(p+at+12,4);
 if(count>(n-at-16)/16||bytes>n-at-16-count*16)return 0;
 mulib_rpm_header h={p+at+16,p+at+16+(size_t)count*16,(size_t)count,(size_t)bytes,at+16+(size_t)count*16+(size_t)bytes};
 *out=h;return 1;
}
static inline int mulib_rpm_tag_at(const mulib_rpm_header *h,size_t i,mulib_rpm_tag *out){
 if(!h||!out||i>=h->count)return 0;
 const unsigned char *p=h->index+i*16;
 uint32_t tag=(uint32_t)mulib_distro_be(p,4),type=(uint32_t)mulib_distro_be(p+4,4),
  off=(uint32_t)mulib_distro_be(p+8,4),count=(uint32_t)mulib_distro_be(p+12,4);
 if(off>h->bytes||type>9)return 0;
 size_t z=0,remain=h->bytes-off;const unsigned char *v=h->store+off;
 if(type==6||type==8||type==9){
  if(type==6&&count!=1)return 0;
  if(count>remain)return 0;
  for(uint32_t j=0;j<count;j++){
   const unsigned char *end=(const unsigned char *)memchr(v+z,0,remain-z);if(!end)return 0;
   z=(size_t)(end-v)+1;
  }
 }else{
  static const unsigned widths[]={0,1,1,2,4,8,0,1};
  size_t w=widths[type];if((!w&&count)||(w&&(off%w||count>remain/w)))return 0;
  z=(size_t)count*w;
 }
 mulib_rpm_tag t={tag,type,count,{v,z}};*out=t;return 1;
}
static inline int mulib_rpm_find(const mulib_rpm_header *h,uint32_t tag,mulib_rpm_tag *out){
 if(!h||!out)return 0;
 for(size_t i=0;i<h->count;i++){mulib_rpm_tag t;if(!mulib_rpm_tag_at(h,i,&t))return 0;if(t.tag==tag){*out=t;return 1;}}
 return 0;
}
static inline int mulib_rpm_open(const unsigned char *p,size_t n,mulib_rpm_package *out){
 if(!p||!out||n<96||memcmp(p,"\xed\xab\xee\xdb",4)||(p[4]!=3&&p[4]!=4))return 0;
 mulib_rpm_package v;
 if(!mulib_rpm_header_open(p,n,96,&v.signature))return 0;
 size_t at=v.signature.end,pad=(8-at%8)%8;
 if(pad>n-at)return 0;
 for(size_t i=0;i<pad;i++)if(p[at+i])return 0;
 if(!mulib_rpm_header_open(p,n,at+pad,&v.header))return 0;
 mulib_rpm_tag t;
 for(size_t i=0;i<v.signature.count;i++)if(!mulib_rpm_tag_at(&v.signature,i,&t))return 0;
 for(size_t i=0;i<v.header.count;i++)if(!mulib_rpm_tag_at(&v.header,i,&t))return 0;
 v.payload.p=p+v.header.end;v.payload.n=n-v.header.end;
 *out=v;return 1;
}
static inline void mulib_rpm_be32_(unsigned char *p,uint32_t v){
 for(unsigned i=0;i<4;i++)p[3-i]=(unsigned char)(v>>(i*8));
}
/* Serialize caller-supplied typed tags, sorted strictly by tag number. Data
 * for integer types is already big-endian. Region/signature tags, if any,
 * must be produced by a signing backend. Writes into caller scratch. */
static inline int mulib_rpm_header_write(const mulib_rpm_tag *tags,size_t n,
 unsigned char *out,size_t cap,size_t *written){
 if((!tags&&n)||!out||!written||cap<16||n>UINT32_MAX||n>(cap-16)/16)return 0;
 size_t start=16+16*n,at=start;
 memset(out,0,start);memcpy(out,"\x8e\xad\xe8\x01",4);mulib_rpm_be32_(out+8,(uint32_t)n);
 for(size_t i=0;i<n;i++){
  const mulib_rpm_tag *t=tags+i;size_t align=t->type==3?2:t->type==4?4:t->type==5?8:1;
  if((i&&tags[i-1].tag>=t->tag)||t->type>9||(!t->data.p&&t->data.n))return 0;
  size_t pad=(align-(at-start)%align)%align;
  if(pad>cap-at||t->data.n>cap-at-pad||at-start+pad>UINT32_MAX)return 0;
  memset(out+at,0,pad);at+=pad;
  unsigned char *idx=out+16+i*16;mulib_rpm_be32_(idx,t->tag);mulib_rpm_be32_(idx+4,t->type);
  mulib_rpm_be32_(idx+8,(uint32_t)(at-start));mulib_rpm_be32_(idx+12,t->count);
  if(t->data.n)memcpy(out+at,t->data.p,t->data.n);
  at+=t->data.n;
  mulib_rpm_header h={out+16,out+start,n,at-start,at};mulib_rpm_tag got;
  if(!mulib_rpm_tag_at(&h,i,&got)||got.data.n!=t->data.n)return 0;
 }
 if(at-start>UINT32_MAX)return 0;
 mulib_rpm_be32_(out+12,(uint32_t)(at-start));*written=at;return 1;
}
/* Package envelope; signature and main header are validated complete streams.
 * This is not a signing operation. The caller supplies payload and lead. */
static inline int mulib_rpm_write(mulib_distro_sink sink,void *ctx,const unsigned char lead[96],
 mulib_distro_view signature,mulib_distro_view header,mulib_distro_view payload){
 mulib_rpm_header s,h;mulib_rpm_tag t;
 if(!sink||!lead||memcmp(lead,"\xed\xab\xee\xdb",4)||(lead[4]!=3&&lead[4]!=4)||
    !mulib_rpm_header_open(signature.p,signature.n,0,&s)||s.end!=signature.n||
    !mulib_rpm_header_open(header.p,header.n,0,&h)||h.end!=header.n||(!payload.p&&payload.n))return 0;
 for(size_t i=0;i<s.count;i++)if(!mulib_rpm_tag_at(&s,i,&t))return 0;
 for(size_t i=0;i<h.count;i++)if(!mulib_rpm_tag_at(&h,i,&t))return 0;
 unsigned char pad[8]={0};size_t z=(8-signature.n%8)%8;
 return sink(ctx,lead,96)&&sink(ctx,signature.p,signature.n)&&(!z||sink(ctx,pad,z))&&
 sink(ctx,header.p,header.n)&&(!payload.n||sink(ctx,payload.p,payload.n));
}
#ifdef __cplusplus
}
#endif
#endif
