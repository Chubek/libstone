#include <assert.h>
#include "mulib-scrape-adaptive.h"
#include "mulib-scrape-template.h"

static size_t find(const mulib_scrape_documentir *d,const char *sel){
    for(size_t i=1;i<d->count;i++)if(mulib_scrape_ir_match(d,i,sel))return i;
    return MSK_NPOS;
}
int main(void){
    const char *html="<main><article id='a'><div><b>A</b></div></article>"
        "<article id='b'><div><b>B</b></div></article>"
        "<article id='c'><aside><b>C</b></aside></article>"
        "<article id='d'><div><b><i>D</i></b></div></article>"
        "<x>same</x><x>same</x></main>";
    mulib_scrape_documentir d={0};assert(mulib_scrape_ir_parse(&d,html,strlen(html),1000,64));
    size_t roots[]={find(&d,"#a"),find(&d,"#b")};
    mulib_scrape_template t={0};msk_buf out={0};
    assert(mulib_scrape_template_learn(&d,roots,2,&t)&&t.count==1);
    assert(mulib_scrape_template_extract(&d,roots[1],&t,&out)&&!strcmp(out.p,"[\"B\"]"));
    size_t before=out.n;
    assert(!mulib_scrape_template_extract(&d,find(&d,"#c"),&t,&out)&&out.n==before);
    assert(!mulib_scrape_template_extract(&d,find(&d,"#d"),&t,&out)&&out.n==before);
    size_t bad[]={roots[0],find(&d,"#c")};
    assert(mulib_scrape_template_learn(&d,bad,2,&t)&&t.count==0);
    assert(!mulib_scrape_template_extract(&d,d.count,&t,&out)&&out.n==before);
    assert(mulib_scrape_template_extract(&d,roots[0],&t,&out));
    mulib_scrape_fingerprint fp;size_t x=find(&d,"x"),node=123;double score=42;
    assert(mulib_scrape_fingerprint_make(&d,x,&fp));
    assert(mulib_scrape_adaptive_find(&d,&fp,"x",.8,0,&node,&score)==-1&&node==123&&score==42);
    assert(!mulib_scrape_adaptive_find(&d,&fp,NULL,NAN,0,&node,&score)&&node==123&&score==42);
    mulib_scrape_template_free(&t);msk_free(&out);mulib_scrape_ir_free(&d);

    msk_buf html2={0};
    for(size_t r=0;r<2;r++){
        assert(msk_put(&html2,"<article>"));
        for(size_t i=0;i<300;i++)assert(msk_put(&html2,"<div>"));
        assert(msk_put(&html2,r?"<b>two</b>":"<b>one</b>"));
        for(size_t i=0;i<300;i++)assert(msk_put(&html2,"</div>"));
        assert(msk_put(&html2,"</article>"));
    }
    assert(mulib_scrape_ir_parse(&d,html2.p,html2.n,2000,400));
    roots[0]=d.nodes[0].first;roots[1]=d.nodes[roots[0]].next;
    assert(mulib_scrape_template_learn(&d,roots,2,&t)&&t.count==1&&t.fields[0].depth==301);
    assert(mulib_scrape_template_extract(&d,roots[1],&t,&out)&&!strcmp(out.p,"[\"two\"]"));
    msk_free(&out);msk_free(&html2);mulib_scrape_template_free(&t);mulib_scrape_ir_free(&d);
    return 0;
}
