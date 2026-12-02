#include <assert.h>
#include <string.h>
#include "mulib-scrape-grid.h"
#include "mulib-scrape-microdata.h"

static size_t find_id(const mulib_scrape_documentir *d, const char *s) {
    for (size_t i=1; i<d->count; i++) if (mulib_scrape_ir_match(d,i,s)) return i;
    return MSK_NPOS;
}
typedef struct { size_t n; int fail; } recorder;
static int emit(void *ctx, msk_view sub, msk_view pred, msk_view val, size_t node, int resource) {
    recorder *r = (recorder *)ctx; (void)node;
    assert(msk_eq(sub,msk_v(r->n == 5 ? "inner&x" : "_:item1")));
    switch (r->n++) {
    case 0: assert(msk_eq(pred,msk_v("rdf:type")) && msk_eq(val,msk_v("Type&A")) && resource); break;
    case 1: assert(msk_eq(pred,msk_v("name")) && msk_eq(val,msk_v("text")) && !resource); break;
    case 2: assert(msk_eq(pred,msk_v("alias")) && msk_eq(val,msk_v("text")) && !resource); break;
    case 3: assert(msk_eq(pred,msk_v("url")) && msk_eq(val,msk_v("/a?x=1&y=2")) && resource); break;
    case 4: assert(msk_eq(pred,msk_v("child")) && msk_eq(val,msk_v("inner&x")) && resource); break;
    case 5: assert(msk_eq(pred,msk_v("when")) && msk_eq(val,msk_v("today")) && !resource); break;
    default: assert(0);
    }
    return !r->fail;
}
int main(void) {
    const char *html = "<div itemscope itemtype='Type&amp;A'><span itemprop='name&#32;alias' href='wrong'>text</span><a itemprop='url' href='/a?x=1&amp;y=2'>link</a><div itemprop='child' itemscope itemid='inner&amp;x'><time itemprop='when'>today</time></div></div>"
      "<table id='outer'><tr><th rowspan='2'>A</th><th colspan='2'>B&quot;C</th></tr><tr><td><table><tr><td>nested</td></tr></table></td><td>D</td></tr></table>"
      "<table id='bad'><tr><td rowspan='2'>x</td></tr><tr><td colspan='2'>y</td></tr></table>";
    mulib_scrape_documentir d = {0};
    assert(mulib_scrape_ir_parse(&d,html,strlen(html),1000,64));
    recorder r = {0}; assert(mulib_scrape_microdata_extract(&d,emit,&r) && r.n==6);
    r.n=0; r.fail=1; assert(!mulib_scrape_microdata_extract(&d,emit,&r) && r.n==1);
    mulib_scrape_grid g = {0};
    assert(mulib_scrape_grid_extract(&d,find_id(&d,"table#outer"),4,4,&g));
    assert(g.rows==2 && g.cols==3);
    assert(!strcmp(g.cells[0],"A") && !strcmp(g.cells[1],"B\"C") && !strcmp(g.cells[2],"B\"C"));
    assert(!strcmp(g.cells[3],"A") && !strcmp(g.cells[4],"nested") && !strcmp(g.cells[5],"D"));
    msk_buf b = {0}; assert(mulib_scrape_grid_csv(&g,&b));
    assert(!strcmp(b.p,"\"A\",\"B\"\"C\",\"B\"\"C\"\r\n\"A\",\"nested\",\"D\"\r\n"));
    assert(!mulib_scrape_grid_extract(&d,find_id(&d,"table#bad"),2,2,&g));
    assert(g.rows==2 && g.cols==3 && !strcmp(g.cells[0],"A"));
    msk_free(&b); mulib_scrape_grid_free(&g); mulib_scrape_ir_free(&d); return 0;
}
