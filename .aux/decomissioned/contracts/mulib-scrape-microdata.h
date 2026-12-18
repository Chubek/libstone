#ifndef MULIB_SCRAPE_MICRODATA_H
#define MULIB_SCRAPE_MICRODATA_H
#include "mulib-scrape-documentir.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*mulib_scrape_statement_fn)(void *ctx, msk_view subject, msk_view predicate, msk_view value, size_t node, int resource);

/* Retained for the RDFa subset, which selects content/resource separately. */
static inline int msk_md_value(const mulib_scrape_documentir *d, size_t id, msk_buf *b) {
    const char *attrs[] = {"content","href","src","data","datetime","value"};
    for (size_t i=0; i<sizeof attrs/sizeof *attrs; i++) {
        msk_view a = mulib_scrape_ir_attr_get(d,id,attrs[i]);
        if (a.p) return msk_decode(b,a);
    }
    return mulib_scrape_ir_text(d,id,b);
}
static inline int msk_md_subject(const mulib_scrape_documentir *d, size_t id, msk_buf *b) {
    msk_view v = mulib_scrape_ir_attr_get(d,id,"itemid");
    if (v.n) return msk_decode(b,v);
    char t[64]; snprintf(t,sizeof t,"_:item%zu",id); return msk_put(b,t);
}
static inline int msk_md_tag(msk_view tag, const char *name) { return msk_ieq(tag,msk_v(name)); }
/* Values follow the element's designated attribute, not arbitrary attributes. */
static inline int msk_md_property_value(const mulib_scrape_documentir *d, size_t id, msk_buf *b, int *resource) {
    msk_view t = mulib_scrape_ir_tag(d,id), v;
    const char *attr = NULL;
    *resource = 0;
    if (msk_md_tag(t,"meta")) attr = "content";
    else if (msk_md_tag(t,"audio") || msk_md_tag(t,"embed") || msk_md_tag(t,"iframe") ||
             msk_md_tag(t,"img") || msk_md_tag(t,"source") || msk_md_tag(t,"track") || msk_md_tag(t,"video")) { attr = "src"; *resource = 1; }
    else if (msk_md_tag(t,"a") || msk_md_tag(t,"area") || msk_md_tag(t,"link")) { attr = "href"; *resource = 1; }
    else if (msk_md_tag(t,"object")) { attr = "data"; *resource = 1; }
    else if (msk_md_tag(t,"data") || msk_md_tag(t,"meter")) attr = "value";
    else if (msk_md_tag(t,"time")) attr = "datetime";
    if (attr) {
        v = mulib_scrape_ir_attr_get(d,id,attr);
        if (v.p) return msk_decode(b,v);
        /* time falls back to text; other designated attributes default empty. */
        if (!msk_md_tag(t,"time")) return 1;
    }
    *resource = 0;
    return mulib_scrape_ir_text(d,id,b);
}
/* Decode entities before splitting space-separated type/property tokens. Views
 * passed to emit are temporary. Callback failure may leave partial output. */
static inline int msk_md_emit_words(mulib_scrape_statement_fn emit, void *ctx, msk_view subject,
                                    msk_view words, msk_view value, size_t id, int resource, int types) {
    msk_buf decoded = MSK_ZERO_INIT;
    if (!msk_decode(&decoded,words)) { msk_free(&decoded); return 0; }
    size_t k = 0;
    while (k < decoded.n) {
        while (k < decoded.n && msk_ws((unsigned char)decoded.p[k])) k++;
        size_t a = k;
        while (k < decoded.n && !msk_ws((unsigned char)decoded.p[k])) k++;
        if (k > a) {
            msk_view word = {decoded.p+a,k-a};
            if (!(types ? emit(ctx,subject,msk_v("rdf:type"),word,id,1)
                        : emit(ctx,subject,word,value,id,resource))) { msk_free(&decoded); return 0; }
        }
    }
    msk_free(&decoded); return 1;
}
/* Nested scopes link to item IDs or synthetic blank IDs. This subset does not
 * follow itemref or resolve relative URLs; URL values retain source spelling. */
static inline int mulib_scrape_microdata_extract(const mulib_scrape_documentir *d, mulib_scrape_statement_fn emit, void *ctx) {
    if (!d || !emit) return 0;
    for (size_t i=1; i<d->count; i++) {
        if (d->nodes[i].text) continue;
        int scope = mulib_scrape_ir_attr_get(d,i,"itemscope").p != NULL;
        msk_view prop = mulib_scrape_ir_attr_get(d,i,"itemprop"), type = mulib_scrape_ir_attr_get(d,i,"itemtype");
        size_t owner = d->nodes[i].parent;
        while (owner != MSK_NPOS && !mulib_scrape_ir_attr_get(d,owner,"itemscope").p) owner = d->nodes[owner].parent;
        msk_buf sub = MSK_ZERO_INIT, val = MSK_ZERO_INIT;
        if (scope && type.n) {
            if (!msk_md_subject(d,i,&sub) || !msk_md_emit_words(emit,ctx,msk_span(sub.p,sub.n),type,msk_span(NULL,0),i,1,1)) goto fail;
            msk_free(&sub);
        }
        if (prop.n && owner != MSK_NPOS) {
            int resource = scope;
            if (!msk_md_subject(d,owner,&sub) || !(scope ? msk_md_subject(d,i,&val) : msk_md_property_value(d,i,&val,&resource)) ||
                !msk_md_emit_words(emit,ctx,msk_span(sub.p,sub.n),prop,msk_span(val.p,val.n),i,resource,0)) goto fail;
        }
        msk_free(&sub); msk_free(&val); continue;
fail:
        msk_free(&sub); msk_free(&val); return 0;
    }
    return 1;
}
#ifdef __cplusplus
}
#endif
#endif
