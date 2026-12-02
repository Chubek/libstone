#include <assert.h>
#include <string.h>
#include "mulib-scrape-rdfa.h"

typedef struct { const char *s, *p, *v; int resource; } expected;
typedef struct { const expected *items; size_t count, seen, stop; } state;
static int eq(msk_view v, const char *s) { return v.n == strlen(s) && (!v.n || !memcmp(v.p,s,v.n)); }
static int emit(void *ctx, msk_view s, msk_view p, msk_view v, size_t node, int resource)
{
    state *st = ctx;
    assert(node && st->seen < st->count);
    const expected *x = &st->items[st->seen++];
    assert(eq(s,x->s) && eq(p,x->p) && eq(v,x->v) && resource == x->resource);
    return st->seen != st->stop;
}
int main(void)
{
    const char *html = "<div about='https://e.test/a?x=1&amp;y=2' vocab='https://schema.org/'>"
        "<span property='name alternateName' content='A &amp; B' resource='ignored'>ignored</span>"
        "<div property='author' typeof='Person'><span property='name'>Ada</span></div>"
        "<div property='publisher' typeof='Organization' resource='#pub'><span property='name'>Press</span></div>"
        "<span about='' vocab='' property='ex:key'>value</span>"
        "</div>";
    mulib_scrape_documentir d = {0};
    assert(mulib_scrape_ir_parse(&d, html, strlen(html), 100, 20));
    size_t author = 0;
    for (size_t i = 1; i < d.count; ++i)
        if (msk_eq(mulib_scrape_ir_attr_get(&d,i,"property"),msk_v("author"))) author = i;
    char blank[64]; snprintf(blank,sizeof blank,"_:rdfa%zu",author);
    const expected e[] = {
        {"https://e.test/a?x=1&y=2","https://schema.org/name","A & B",0},
        {"https://e.test/a?x=1&y=2","https://schema.org/alternateName","A & B",0},
        {"https://e.test/a?x=1&y=2","https://schema.org/author",blank,1},
        {blank,"rdf:type","https://schema.org/Person",1},
        {blank,"https://schema.org/name","Ada",0},
        {"https://e.test/a?x=1&y=2","https://schema.org/publisher","#pub",1},
        {"#pub","rdf:type","https://schema.org/Organization",1},
        {"#pub","https://schema.org/name","Press",0},
        {"https://base/","ex:key","value",0}
    };
    state st = {e,sizeof e/sizeof *e,0,0};
    assert(mulib_scrape_rdfa_extract(&d,"https://base/",emit,&st));
    assert(st.seen == st.count);
    st.seen=0; st.stop=3;
    assert(!mulib_scrape_rdfa_extract(&d,"https://base/",emit,&st) && st.seen==3);
    assert(!mulib_scrape_rdfa_extract(NULL,"x",emit,&st));
    mulib_scrape_ir_free(&d);
    return 0;
}
