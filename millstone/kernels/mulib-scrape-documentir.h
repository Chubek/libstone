/* Owned, source-offset preserving HTML document IR. Bounded lexical HTML profile. */
#ifndef MULIB_SCRAPE_DOCUMENTIR_H
#define MULIB_SCRAPE_DOCUMENTIR_H
#include "detail/mulib-scrape-kit.h"
#define MULIB_SCRAPE_IR_NONE SIZE_MAX
typedef struct {size_t off,len;} mulib_scrape_ir_span;
typedef struct {mulib_scrape_ir_span name,value;} mulib_scrape_ir_attr;
typedef struct {mulib_scrape_ir_span tag,source;size_t parent,first,last,next,attr,attrs;unsigned text;} mulib_scrape_ir_node;
typedef struct {char *html;size_t bytes;mulib_scrape_ir_node *nodes;size_t count,cap;mulib_scrape_ir_attr *attributes;size_t acount,acap;} mulib_scrape_documentir;
static inline void mulib_scrape_ir_free(mulib_scrape_documentir *d){if(d){mulib_scrape_documentir empty=MSK_ZERO_INIT;free(d->html);free(d->nodes);free(d->attributes);*d=empty;}}
static inline msk_view mulib_scrape_ir_view(const mulib_scrape_documentir *d,mulib_scrape_ir_span s){return d&&d->html&&s.off<=d->bytes&&s.len<=d->bytes-s.off?msk_span(d->html+s.off,s.len):msk_span(NULL,0);}
static inline msk_view mulib_scrape_ir_tag(const mulib_scrape_documentir *d,size_t id){return d&&id<d->count?mulib_scrape_ir_view(d,d->nodes[id].tag):msk_span(NULL,0);}
/* Returns presence separately from value so empty/boolean attributes are distinguishable
 * from absent ones. The optional borrowed value expires with the document. */
static inline int mulib_scrape_ir_attr_find(const mulib_scrape_documentir *d,size_t id,const char *name,msk_view *value){if(!d||id>=d->count||!name)return 0;const mulib_scrape_ir_node *n=&d->nodes[id];msk_view key=msk_v(name);for(size_t i=0;i<n->attrs;i++){const mulib_scrape_ir_attr *a=&d->attributes[n->attr+i];if(msk_ieq(mulib_scrape_ir_view(d,a->name),key)){if(value)*value=mulib_scrape_ir_view(d,a->value);return 1;}}return 0;}
static inline msk_view mulib_scrape_ir_attr_get(const mulib_scrape_documentir *d,size_t id,const char *name){msk_view value=MSK_ZERO_INIT;(void)mulib_scrape_ir_attr_find(d,id,name,&value);return value;}
static inline int msk_ir_name(unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c==':'||c=='.';}
static inline int msk_ir_void(msk_view t){const char *tags[]={"area","base","br","col","embed","hr","img","input","link","meta","param","source","track","wbr"};for(size_t i=0;i<sizeof tags/sizeof *tags;i++)if(msk_ieq(t,msk_v(tags[i])))return 1;return 0;}
static inline int msk_ir_raw(msk_view t){return msk_ieq(t,msk_v("script"))||msk_ieq(t,msk_v("style"))||msk_ieq(t,msk_v("textarea"))||msk_ieq(t,msk_v("title"));}
static inline size_t msk_ir_add(mulib_scrape_documentir *d,mulib_scrape_ir_node n,size_t max){
    if(d->count>=max)return MSK_NPOS;
    mulib_scrape_ir_node *nodes=(mulib_scrape_ir_node *)msk_reserve(d->nodes,&d->cap,d->count+1,sizeof n);
    if(!nodes)return MSK_NPOS;
    d->nodes=nodes;
    size_t id=d->count++;
    n.first=n.last=n.next=MSK_NPOS;
    nodes[id]=n;
    if(n.parent!=MSK_NPOS){
        mulib_scrape_ir_node *p=&nodes[n.parent];
        if(p->last!=MSK_NPOS)nodes[p->last].next=id;
        else p->first=id;
        p->last=id;
    }
    return id;
}
static inline int msk_ir_text(mulib_scrape_documentir *d,size_t parent,size_t a,size_t b,size_t max){
    if(a==b)return 1;
    mulib_scrape_ir_node n=MSK_ZERO_INIT;
    n.source.off=a;
    n.source.len=b-a;
    n.parent=parent;
    n.text=1;
    return msk_ir_add(d,n,max)!=MSK_NPOS;
}
/* On failure leaves a zero-initialized or previously valid destination unchanged. */
static inline int mulib_scrape_ir_parse(mulib_scrape_documentir *out,const char *html,size_t len,size_t max_nodes,size_t max_depth){
    msk_view input=msk_span(html,len);
    if(!out||(!html&&len)||len>=MSK_MAX_BYTES||(len&&memchr(html,0,len))||
       !msk_valid_utf8(input)||!max_nodes||!max_depth||max_depth>4096)return 0;
    mulib_scrape_documentir d=MSK_ZERO_INIT;
    d.html=msk_dup(input);
    if(!d.html)return 0;
    d.bytes=len;
    const char *s=d.html;
    size_t stack[4097],depth=1,i=0;
    mulib_scrape_ir_node root=MSK_ZERO_INIT;
    root.parent=MSK_NPOS;
    root.source.len=len;
    stack[0]=msk_ir_add(&d,root,max_nodes);
    if(stack[0]==MSK_NPOS)goto fail;
    while(i<len){
        size_t parent=stack[depth-1],start=i;
        if(s[i]!='<'){
            while(i<len&&s[i]!='<')i++;
            if(!msk_ir_text(&d,parent,start,i,max_nodes))goto fail;
            continue;
        }
        if(i+4<=len&&!memcmp(s+i,"<!--",4)){
            i+=4;
            while(i+3<=len&&memcmp(s+i,"-->",3))i++;
            if(i+3>len)goto fail;
            i+=3;
            continue;
        }
        i++;
        if(i<len&&(s[i]=='!'||s[i]=='?')){
            while(i<len&&s[i]!='>')i++;
            if(i==len)goto fail;
            i++;
            continue;
        }
        int closing=i<len&&s[i]=='/';
        if(closing)i++;
        size_t name=i;
        while(i<len&&msk_ir_name((unsigned char)s[i]))i++;
        if(i==name){
            i=start+1;
            if(!msk_ir_text(&d,parent,start,i,max_nodes))goto fail;
            continue;
        }
        msk_view tag=msk_span(s+name,i-name);
        if(closing){
            while(i<len&&s[i]!='>')i++;
            if(i==len)goto fail;
            i++;
            for(size_t k=depth;k>1;k--){
                if(!msk_ieq(tag,mulib_scrape_ir_tag(&d,stack[k-1])))continue;
                while(depth>=k){
                    mulib_scrape_ir_node *node=&d.nodes[stack[--depth]];
                    node->source.len=i-node->source.off;
                }
                break;
            }
            continue;
        }
        mulib_scrape_ir_node n=MSK_ZERO_INIT;
        n.tag.off=name;
        n.tag.len=tag.n;
        n.source.off=start;
        n.parent=parent;
        n.attr=d.acount;
        int self=0;
        while(i<len){
            while(i<len&&msk_ws((unsigned char)s[i]))i++;
            if(i==len)goto fail;
            if(s[i]=='>'){i++;break;}
            if(s[i]=='/'&&i+1<len&&s[i+1]=='>'){self=1;i+=2;break;}
            size_t an=i;
            while(i<len&&!msk_ws((unsigned char)s[i])&&s[i]!='='&&s[i]!='>'&&
                  s[i]!='/'&&s[i]!='<'&&s[i]!='\''&&s[i]!='"')i++;
            if(i==an)goto fail;
            size_t al=i-an;
            while(i<len&&msk_ws((unsigned char)s[i]))i++;
            size_t av=i,vl=0;
            if(i<len&&s[i]=='='){
                i++;
                while(i<len&&msk_ws((unsigned char)s[i]))i++;
                if(i==len)goto fail;
                if(s[i]=='\''||s[i]=='"'){
                    char quote=s[i++];
                    av=i;
                    while(i<len&&s[i]!=quote)i++;
                    if(i==len)goto fail;
                    vl=i-av;
                    i++;
                }else{
                    av=i;
                    while(i<len&&!msk_ws((unsigned char)s[i])&&s[i]!='>')i++;
                    vl=i-av;
                }
            }
            mulib_scrape_ir_attr *attributes=(mulib_scrape_ir_attr *)msk_reserve(
                d.attributes,&d.acap,d.acount+1,sizeof *d.attributes);
            if(!attributes)goto fail;
            d.attributes=attributes;
            mulib_scrape_ir_attr attribute={{an,al},{av,vl}};
            d.attributes[d.acount++]=attribute;
            n.attrs++;
        }
        if(!i||s[i-1]!='>')goto fail;
        n.source.len=i-start;
        size_t id=msk_ir_add(&d,n,max_nodes);
        if(id==MSK_NPOS)goto fail;
        if(self||msk_ir_void(tag))continue;
        if(msk_ir_raw(tag)){
            size_t body=i;
            while(i<len){
                size_t after=i+2+tag.n;
                if(s[i]=='<'&&after<=len&&s[i+1]=='/'&&msk_ieq(msk_span(s+i+2,tag.n),tag)&&
                   (after==len||s[after]=='>'||msk_ws((unsigned char)s[after])))break;
                i++;
            }
            if(!msk_ir_text(&d,id,body,i,max_nodes))goto fail;
            if(i<len){
                while(i<len&&s[i]!='>')i++;
                if(i==len)goto fail;
                i++;
            }
            d.nodes[id].source.len=i-start;
            continue;
        }
        if(depth>max_depth)goto fail;
        stack[depth++]=id;
    }
    while(depth>1){
        mulib_scrape_ir_node *node=&d.nodes[stack[--depth]];
        node->source.len=len-node->source.off;
    }
    mulib_scrape_ir_free(out);
    *out=d;
    return 1;
fail:
    mulib_scrape_ir_free(&d);
    return 0;
}
static inline int mulib_scrape_ir_match(const mulib_scrape_documentir *d,size_t id,const char *selector){if(!d||id==0||id>=d->count||d->nodes[id].text||!selector||!*selector)return 0;msk_view s=msk_v(selector);size_t i=0;if(s.p[0]=='*')i++;else if(s.p[0]!='.'&&s.p[0]!='#'){while(i<s.n&&s.p[i]!='.'&&s.p[i]!='#')i++;if(!msk_ieq(mulib_scrape_ir_tag(d,id),msk_span(s.p,i)))return 0;}while(i<s.n){char kind=s.p[i++];if(kind!='.'&&kind!='#')return 0;size_t a=i;while(i<s.n&&s.p[i]!='.'&&s.p[i]!='#')i++;if(i==a)return 0;msk_view v={s.p+a,i-a};if(kind=='#'){if(!msk_eq(mulib_scrape_ir_attr_get(d,id,"id"),v))return 0;}else if(!msk_hasword(mulib_scrape_ir_attr_get(d,id,"class"),v))return 0;}return 1;}
static inline int msk_ir_hidden(const mulib_scrape_documentir *d,size_t id){msk_view t=mulib_scrape_ir_tag(d,id);return msk_ieq(t,msk_v("script"))||msk_ieq(t,msk_v("style"))||msk_ieq(t,msk_v("template"))||msk_ieq(t,msk_v("noscript"))||mulib_scrape_ir_attr_find(d,id,"hidden",NULL);}
static inline int mulib_scrape_ir_text(const mulib_scrape_documentir *d,size_t root,msk_buf *out){if(!d||root>=d->count||!out)return 0;msk_buf tmp=MSK_ZERO_INIT,clean=MSK_ZERO_INIT;int space=0;size_t id=root;while(id!=MSK_NPOS){const mulib_scrape_ir_node *n=&d->nodes[id];if(n->text){msk_view v=mulib_scrape_ir_view(d,n->source);if(!msk_decode(&tmp,v)||!msk_put(&tmp," "))goto fail;}else if(!msk_ir_hidden(d,id)&&n->first!=MSK_NPOS){id=n->first;continue;}while(id!=root&&d->nodes[id].next==MSK_NPOS)id=d->nodes[id].parent;if(id==root)break;id=d->nodes[id].next;}for(size_t i=0;i<tmp.n;i++){if(msk_ws((unsigned char)tmp.p[i]))space=1;else{if(space&&clean.n&&!msk_put(&clean," "))goto fail;space=0;if(!msk_add(&clean,tmp.p+i,1))goto fail;}}if(!msk_add(out,clean.p,clean.n))goto fail;msk_free(&tmp);msk_free(&clean);return 1;fail:msk_free(&tmp);msk_free(&clean);return 0;}
static inline int mulib_scrape_ir_json(const mulib_scrape_documentir *d,msk_buf *out){if(!d||!out)return 0;msk_buf b=MSK_ZERO_INIT;if(!msk_put(&b,"["))goto fail;for(size_t i=0;i<d->count;i++){const mulib_scrape_ir_node *n=&d->nodes[i];char s[160];snprintf(s,sizeof s,"%s{\"id\":%zu,\"parent\":",i?",":"",i);if(!msk_put(&b,s))goto fail;if(n->parent==MSK_NPOS){if(!msk_put(&b,"null"))goto fail;}else{snprintf(s,sizeof s,"%zu",n->parent);if(!msk_put(&b,s))goto fail;}snprintf(s,sizeof s,",\"offset\":%zu,\"length\":%zu,\"tag\":",n->source.off,n->source.len);if(!msk_put(&b,s)||!msk_jsonstr(&b,mulib_scrape_ir_tag(d,i)))goto fail;if(n->text){if(!msk_put(&b,",\"text\":")||!msk_jsonstr(&b,mulib_scrape_ir_view(d,n->source)))goto fail;}if(!msk_put(&b,",\"attributes\":["))goto fail;for(size_t j=0;j<n->attrs;j++){const mulib_scrape_ir_attr *a=&d->attributes[n->attr+j];if((j&&!msk_put(&b,","))||!msk_put(&b,"[")||!msk_jsonstr(&b,mulib_scrape_ir_view(d,a->name))||!msk_put(&b,",")||!msk_jsonstr(&b,mulib_scrape_ir_view(d,a->value))||!msk_put(&b,"]"))goto fail;}if(!msk_put(&b,"]}"))goto fail;}if(!msk_put(&b,"]")||!msk_add(out,b.p,b.n))goto fail;msk_free(&b);return 1;fail:msk_free(&b);return 0;}
#endif
