#ifndef MULIB_SCRAPE_TEMPLATE_H
#define MULIB_SCRAPE_TEMPLATE_H
#include "mulib-scrape-repeated.h"

/* tags contains the root and intermediate element tags, excluding the leaf. */
typedef struct {size_t *path;size_t depth;char *tag;char **tags;} mulib_scrape_template_field;
typedef struct {mulib_scrape_template_field *fields;size_t count,cap;} mulib_scrape_template;

static inline void mulib_scrape_template_free(mulib_scrape_template *t){
    if(!t)return;
    for(size_t i=0;i<t->count;i++){
        mulib_scrape_template_field *f=&t->fields[i];
        if(f->tags)for(size_t j=0;j<f->depth;j++)free(f->tags[j]);
        free(f->tags);free(f->path);free(f->tag);
    }
    mulib_scrape_template empty=MSK_ZERO_INIT;
    free(t->fields);*t=empty;
}
static inline size_t msk_template_at(const mulib_scrape_documentir *d,size_t root,const size_t *path,size_t depth){
    if(!d||root>=d->count||d->nodes[root].text||(depth&&!path))return MSK_NPOS;
    for(size_t k=0;k<depth;k++){
        size_t n=0,i=d->nodes[root].first;
        while(i!=MSK_NPOS){if(!d->nodes[i].text&&n++==path[k])break;i=d->nodes[i].next;}
        if(i==MSK_NPOS)return i;
        root=i;
    }
    return root;
}
static inline int msk_template_leaf(const mulib_scrape_documentir *d,size_t id){
    for(size_t i=d->nodes[id].first;i!=MSK_NPOS;i=d->nodes[i].next)if(!d->nodes[i].text)return 0;
    return 1;
}
/* Match the complete element path, not just its ordinal indices and leaf tag. */
static inline size_t msk_template_match(const mulib_scrape_documentir *d,size_t root,const mulib_scrape_template_field *f){
    if(!d||!f||root>=d->count||d->nodes[root].text||!f->tag||(f->depth&&(!f->path||!f->tags)))return MSK_NPOS;
    for(size_t k=0;k<f->depth;k++){
        if(!f->tags[k]||!msk_ieq(mulib_scrape_ir_tag(d,root),msk_v(f->tags[k])))return MSK_NPOS;
        root=msk_template_at(d,root,f->path+k,1);
        if(root==MSK_NPOS)return root;
    }
    return msk_ieq(mulib_scrape_ir_tag(d,root),msk_v(f->tag))&&msk_template_leaf(d,root)?root:MSK_NPOS;
}
/* Learn variable leaf-element text paths shared by all supplied record roots.
 * out must be zero-initialized or a previously valid template; failures leave it unchanged. */
static inline int mulib_scrape_template_learn(const mulib_scrape_documentir *d,const size_t *roots,size_t n,mulib_scrape_template *out){
    if(!d||!roots||n<2||!out)return 0;
    for(size_t i=0;i<n;i++)if(roots[i]>=d->count||d->nodes[roots[i]].text)return 0;
    mulib_scrape_template t=MSK_ZERO_INIT;size_t *rev=NULL,rcap=0;
    for(size_t id=roots[0];id<d->count;id++){
        if(d->nodes[id].text||!msk_template_leaf(d,id))continue;
        size_t dep=0,p=id;
        while(p!=roots[0]&&p!=MSK_NPOS){
            size_t par=d->nodes[p].parent;if(par==MSK_NPOS)break;
            size_t k=0,j=d->nodes[par].first;
            for(;j!=MSK_NPOS&&j!=p;j=d->nodes[j].next)if(!d->nodes[j].text)k++;
            if(j==MSK_NPOS)goto fail;
            size_t *grown=(size_t *)msk_reserve(rev,&rcap,dep+1,sizeof *rev);
            if(!grown)goto fail;
            rev=grown;
            rev[dep++]=k;p=par;
        }
        if(p!=roots[0])continue;
        mulib_scrape_template_field *fields=(mulib_scrape_template_field *)msk_reserve(
            t.fields,&t.cap,t.count+1,sizeof *t.fields);
        if(!fields)goto fail;
        t.fields=fields;
        mulib_scrape_template_field *f=&t.fields[t.count++];
        mulib_scrape_template_field field=MSK_ZERO_INIT;
        *f=field;f->depth=dep;
        f->tag=msk_dup(mulib_scrape_ir_tag(d,id));
        if(dep){
            f->path=(size_t *)malloc(dep*sizeof *f->path);
            f->tags=(char **)calloc(dep,sizeof *f->tags);
        }
        if(!f->tag||(dep&&(!f->path||!f->tags)))goto fail;
        p=roots[0];
        for(size_t j=0;j<dep;j++){
            f->path[j]=rev[dep-j-1];f->tags[j]=msk_dup(mulib_scrape_ir_tag(d,p));
            if(!f->tags[j])goto fail;
            p=msk_template_at(d,p,f->path+j,1);
            if(p==MSK_NPOS)goto fail;
        }
        msk_buf a=MSK_ZERO_INIT;if(!mulib_scrape_ir_text(d,id,&a))goto fail;
        int variable=0,ok=1;
        for(size_t j=1;j<n;j++){
            size_t x=msk_template_match(d,roots[j],f);
            if(x==MSK_NPOS){ok=0;break;}
            msk_buf b=MSK_ZERO_INIT;
            if(!mulib_scrape_ir_text(d,x,&b)){msk_free(&a);msk_free(&b);goto fail;}
            if(!msk_eq(msk_span(a.p,a.n),msk_span(b.p,b.n)))variable=1;
            msk_free(&b);
        }
        msk_free(&a);
        if(!ok||!variable){
            for(size_t j=0;j<f->depth;j++)free(f->tags[j]);
            free(f->tags);free(f->path);free(f->tag);t.count--;
        }
    }
    free(rev);mulib_scrape_template_free(out);*out=t;return 1;
fail:
    free(rev);mulib_scrape_template_free(&t);return 0;
}
/* Appends a JSON array atomically on success. */
static inline int mulib_scrape_template_extract(const mulib_scrape_documentir *d,size_t root,const mulib_scrape_template *t,msk_buf *out){
    if(!d||root>=d->count||d->nodes[root].text||!t||!out||(t->count&&!t->fields))return 0;
    msk_buf b=MSK_ZERO_INIT;if(!msk_put(&b,"["))goto fail;
    for(size_t i=0;i<t->count;i++){
        size_t x=msk_template_match(d,root,&t->fields[i]);if(x==MSK_NPOS)goto fail;
        msk_buf s=MSK_ZERO_INIT;int ok=mulib_scrape_ir_text(d,x,&s)&&(!i||msk_put(&b,","))&&msk_jsonstr(&b,msk_span(s.p,s.n));
        msk_free(&s);if(!ok)goto fail;
    }
    if(!msk_put(&b,"]")||!msk_add(out,b.p,b.n))goto fail;
    msk_free(&b);return 1;
fail:msk_free(&b);return 0;
}
#endif
