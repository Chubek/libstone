#include <assert.h>
#include <string.h>
#include "mulib-scrape-repeated.h"
#include "mulib-scrape-article.h"

static size_t find(const mulib_scrape_documentir *d,const char *s) {
    for(size_t i=1;i<d->count;i++)if(mulib_scrape_ir_match(d,i,s))return i;
    return MSK_NPOS;
}
int main(void) {
    const char *html="<body><div hidden><article id='bad'><p>Secret</p><p>Secret</p></article></div>"
      "<main id='good'><p>Visible story</p></main><ul><li><b>A</b></li> text "
      "<li><i>B</i></li><li><b>C</b></li><li><i>D</i></li><li><b>E</b></li></ul></body>";
    mulib_scrape_documentir d={0};
    assert(mulib_scrape_ir_parse(&d,html,strlen(html),100,32));
    mulib_scrape_repeat_group groups[8];size_t n=0;
    assert(mulib_scrape_repeated_find(&d,2,NULL,0,&n));
    assert(n>=2);
    assert(mulib_scrape_repeated_find(&d,2,groups,8,&n));
    size_t ul=find(&d,"ul"),k=0;
    while(k<n&&groups[k].parent!=ul)k++;
    assert(k+1<n&&groups[k].count==3&&groups[k+1].count==2);
    size_t members[2],m=0;
    assert(mulib_scrape_repeated_members(&d,&groups[k],members,2,&m)&&m==3);
    assert(members[0]==groups[k].first&&members[1]>members[0]);
    mulib_scrape_fingerprint fp;
    assert(mulib_scrape_fingerprint_make(&d,members[0],&fp));
    assert(fp.tag==groups[k].tag&&fp.shape==groups[k].shape);
    assert(!mulib_scrape_repeated_find(&d,1,NULL,0,&n));
    msk_buf out={0};size_t chosen=0;
    assert(msk_put(&out,"prefix: "));
    assert(mulib_scrape_article_extract(&d,&out,&chosen));
    assert(chosen==find(&d,"#good"));
    assert(!strcmp(out.p,"prefix: Visible story"));
    msk_free(&out);mulib_scrape_ir_free(&d);
    html="<div hidden><article><p>hidden</p></article></div>plain";
    assert(mulib_scrape_ir_parse(&d,html,strlen(html),100,32));
    assert(mulib_scrape_article_extract(&d,&out,&chosen));
    assert(chosen==0&&!strcmp(out.p,"plain"));
    msk_free(&out);mulib_scrape_ir_free(&d);
    return 0;
}
