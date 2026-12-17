#ifndef MULIB_SCRAPE_RDFA_H
#define MULIB_SCRAPE_RDFA_H
#include "mulib-scrape-microdata.h"

/* RDFa Lite subset. Unprefixed terms use the nearest vocab; CURIEs and URI
 * references are emitted as written (not expanded or resolved). A property
 * with typeof and no explicit resource gets a deterministic blank node.
 * Views passed to emit are valid only until the callback returns. Returning 0
 * stops extraction immediately; already emitted statements are not rolled back.
 * This is not a full RDFa processor: prefix mappings, rel/rev, datatypes,
 * language tags and HTML base resolution are not implemented. */
static inline msk_view
msk_rdfa_resource(const mulib_scrape_documentir *d, size_t id)
{
    msk_view v = mulib_scrape_ir_attr_get(d, id, "resource");
    if (!v.p) v = mulib_scrape_ir_attr_get(d, id, "href");
    if (!v.p) v = mulib_scrape_ir_attr_get(d, id, "src");
    return v;
}

/* Subject established at this element, if any, for itself and descendants. */
static inline int
msk_rdfa_subject(const mulib_scrape_documentir *d, size_t id,
                 const char *base, msk_buf *out)
{
    for (size_t p = id; p != MSK_NPOS; p = d->nodes[p].parent) {
        msk_view a = mulib_scrape_ir_attr_get(d, p, "about");
        if (a.p) return a.n ? msk_decode(out, a) : msk_put(out, base);
        msk_view type = mulib_scrape_ir_attr_get(d, p, "typeof");
        if (type.n) {
            msk_view r = msk_rdfa_resource(d, p);
            if (r.p) return r.n ? msk_decode(out, r) : msk_put(out, base);
            if (mulib_scrape_ir_attr_get(d, p, "property").n) {
                char blank[64];
                snprintf(blank, sizeof blank, "_:rdfa%zu", p);
                return msk_put(out, blank);
            }
        }
    }
    return msk_put(out, base);
}

static inline int
msk_rdfa_words(mulib_scrape_statement_fn emit, void *ctx, msk_view words,
               msk_view vocab, msk_view subject, msk_view value,
               size_t id, int resource, int types)
{
    size_t k = 0;
    while (k < words.n) {
        while (k < words.n && msk_ws((unsigned char)words.p[k])) ++k;
        size_t a = k;
        while (k < words.n && !msk_ws((unsigned char)words.p[k])) ++k;
        if (k == a) continue;
        msk_view word = {words.p + a, k - a};
        msk_buf expanded = MSK_ZERO_INIT;
        if ((vocab.n && !memchr(word.p, ':', word.n) &&
             !msk_add(&expanded, vocab.p, vocab.n)) ||
            !msk_add(&expanded, word.p, word.n)) {
            msk_free(&expanded);
            return 0;
        }
        msk_view term = {expanded.p, expanded.n};
        int ok = types ? emit(ctx, subject, msk_v("rdf:type"), term, id, 1)
                       : emit(ctx, subject, term, value, id, resource);
        msk_free(&expanded);
        if (!ok) return 0;
    }
    return 1;
}

static inline int
mulib_scrape_rdfa_extract(const mulib_scrape_documentir *d, const char *base,
                          mulib_scrape_statement_fn emit, void *ctx)
{
    if (!d || !base || !emit) return 0;
    for (size_t i = 1; i < d->count; ++i) {
        if (d->nodes[i].text) continue;
        msk_view prop = mulib_scrape_ir_attr_get(d, i, "property");
        msk_view type = mulib_scrape_ir_attr_get(d, i, "typeof");
        if (!prop.n && !type.n) continue;
        msk_buf subject = MSK_ZERO_INIT, typed = MSK_ZERO_INIT;
        msk_buf value = MSK_ZERO_INIT, vocab = MSK_ZERO_INIT;
        msk_buf props = MSK_ZERO_INIT, types = MSK_ZERO_INIT;
        msk_view about = mulib_scrape_ir_attr_get(d, i, "about");
        msk_view resource = msk_rdfa_resource(d, i);
        msk_view content = mulib_scrape_ir_attr_get(d, i, "content");
        msk_view voc = MSK_ZERO_INIT;
        size_t owner = (prop.n && type.n && !about.p) ? d->nodes[i].parent : i;
        int is_resource = 0;
        for (size_t p = i; p != MSK_NPOS; p = d->nodes[p].parent) {
            voc = mulib_scrape_ir_attr_get(d, p, "vocab");
            if (voc.p) break;
        }
        if (!msk_decode(&vocab, voc) || !msk_decode(&props, prop) ||
            !msk_decode(&types, type)) goto fail;
        /* An explicit about applies to the property itself; otherwise a typed
         * property's object is the nested subject, not the property's subject. */
        if (owner == MSK_NPOS ? !msk_put(&subject, base)
                              : !msk_rdfa_subject(d, owner, base, &subject)) goto fail;
        if (type.n && !msk_rdfa_subject(d, i, base, &typed)) goto fail;
        if (prop.n) {
            if (content.p) {
                if (!msk_decode(&value, content)) goto fail;
            } else if (type.n && !about.p) {
                if (!msk_add(&value, typed.p, typed.n)) goto fail;
                is_resource = 1;
            } else if (resource.p) {
                if (!msk_decode(&value, resource)) goto fail;
                is_resource = 1;
            } else if (!mulib_scrape_ir_text(d, i, &value)) goto fail;
            if (!msk_rdfa_words(emit, ctx, msk_span(props.p, props.n),
                                msk_span(vocab.p, vocab.n),
                                msk_span(subject.p, subject.n),
                                msk_span(value.p, value.n), i, is_resource, 0)) goto fail;
        }
        if (type.n && !msk_rdfa_words(emit, ctx, msk_span(types.p, types.n),
                                       msk_span(vocab.p, vocab.n),
                                       msk_span(typed.p, typed.n),
                                       msk_span(NULL, 0), i, 1, 1)) goto fail;
        msk_free(&subject); msk_free(&typed); msk_free(&value);
        msk_free(&vocab); msk_free(&props); msk_free(&types);
        continue;
    fail:
        msk_free(&subject); msk_free(&typed); msk_free(&value);
        msk_free(&vocab); msk_free(&props); msk_free(&types);
        return 0;
    }
    return 1;
}
#endif
