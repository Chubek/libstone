#ifndef MULIB_SCRAPE_FINGERPRINT_H
#define MULIB_SCRAPE_FINGERPRINT_H
#include "mulib-scrape-documentir.h"
typedef struct {uint64_t tag,id,classes,shape,parent,text;size_t children;} mulib_scrape_fingerprint;
static inline uint64_t msk_fp_fold(msk_view v){uint64_t h=UINT64_C(14695981039346656037);for(size_t i=0;i<v.n;i++){h^=msk_lower((unsigned char)v.p[i]);h*=UINT64_C(1099511628211);}return v.n?h:0;}
static inline uint64_t msk_fp_words(msk_view v){uint64_t h=0;size_t i=0;while(i<v.n){while(i<v.n&&msk_ws((unsigned char)v.p[i]))i++;size_t a=i;while(i<v.n&&!msk_ws((unsigned char)v.p[i]))i++;if(i>a){uint64_t w=msk_hash(msk_span(v.p+a,i-a));h|=UINT64_C(1)<<(w%64);h|=UINT64_C(1)<<((w>>16)%64);}}return h;}
static inline int mulib_scrape_fingerprint_make(const mulib_scrape_documentir *d,size_t id,mulib_scrape_fingerprint *out){if(!d||!out||!id||id>=d->count||d->nodes[id].text)return 0;mulib_scrape_fingerprint f=MSK_ZERO_INIT;f.tag=msk_fp_fold(mulib_scrape_ir_tag(d,id));msk_view v=mulib_scrape_ir_attr_get(d,id,"id");f.id=v.n?msk_hash(v):0;f.classes=msk_fp_words(mulib_scrape_ir_attr_get(d,id,"class"));f.parent=msk_fp_fold(mulib_scrape_ir_tag(d,d->nodes[id].parent));f.shape=UINT64_C(14695981039346656037);for(size_t i=d->nodes[id].first;i!=MSK_NPOS;i=d->nodes[i].next)if(!d->nodes[i].text){f.shape^=msk_fp_fold(mulib_scrape_ir_tag(d,i));f.shape*=UINT64_C(1099511628211);f.children++;}msk_buf text=MSK_ZERO_INIT;if(!mulib_scrape_ir_text(d,id,&text))return 0;f.text=msk_fp_words(msk_span(text.p,text.n));msk_free(&text);*out=f;return 1;}
static inline unsigned msk_pop(uint64_t x){unsigned n=0;while(x){x&=x-1;n++;}return n;}
static inline double msk_jaccard(uint64_t a,uint64_t b){return (a|b)?(double)msk_pop(a&b)/msk_pop(a|b):1.;}
/* A missing ID on both sides agrees, just like two empty class/text sets.
 * This makes similarity reflexive even for the common case of ID-less nodes. */
static inline double mulib_scrape_fingerprint_similarity(mulib_scrape_fingerprint a,mulib_scrape_fingerprint b){return .25*(a.tag==b.tag)+.20*msk_jaccard(a.classes,b.classes)+.20*(a.shape==b.shape)+.10*(a.parent==b.parent)+.15*msk_jaccard(a.text,b.text)+.10*(a.id==b.id);}
#endif
