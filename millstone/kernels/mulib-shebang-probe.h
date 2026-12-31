/* Byte-exact custom magic matching and deterministic dispatch. */
#ifndef MULIB_SHEBANG_PROBE_H
#define MULIB_SHEBANG_PROBE_H
#include "detail/mulib-shebang-core.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
 const unsigned char *magic,*mask;size_t offset,length;
 unsigned priority;size_t id;
} mulib_shebang_rule;
static inline int mulib_shebang_rule_valid(const mulib_shebang_rule *r){
 if(!r||!r->magic||!r->length||r->offset>MULIB_SHEBANG_HEADER_LIMIT||
    r->length>MULIB_SHEBANG_HEADER_LIMIT-r->offset)return 0;
 unsigned any=0;for(size_t i=0;i<r->length;i++)any|=r->mask?r->mask[i]:255;
 return any!=0;
}
static inline int mulib_shebang_match(const void *p,size_t n,const mulib_shebang_rule *r){
 if(!p||!mulib_shebang_rule_valid(r)||r->offset>n||r->length>n-r->offset)return 0;
 const unsigned char *s=(const unsigned char *)p+r->offset;
 for(size_t i=0;i<r->length;i++)if((s[i]^r->magic[i])&(r->mask?r->mask[i]:255))return 0;
 return 1;
}
/* Highest priority wins, then longest mask length. A remaining tie is an error. */
static inline int mulib_shebang_dispatch(const void *p,size_t n,const mulib_shebang_rule *r,size_t nr,size_t *id){
 if(!id||(!p&&n)||(!r&&nr))return MULIB_SBANG_INVALID;
 size_t best=SIZE_MAX;int tie=0;
 for(size_t i=0;i<nr;i++){
  if(!mulib_shebang_rule_valid(r+i))return MULIB_SBANG_INVALID;
  if(!mulib_shebang_match(p,n,r+i))continue;
  if(best==SIZE_MAX||r[i].priority>r[best].priority||
    (r[i].priority==r[best].priority&&r[i].length>r[best].length)){best=i;tie=0;}
  else if(r[i].priority==r[best].priority&&r[i].length==r[best].length)tie=1;
 }
 if(best==SIZE_MAX)return MULIB_SBANG_NOMATCH;
 if(tie)return MULIB_SBANG_AMBIGUOUS;
 *id=r[best].id;return MULIB_SBANG_OK;
}
#ifdef __cplusplus
}
#endif
#endif
