/* Shared private C11 utilities for the scraping extensions. No external dependencies. */
#ifndef MULIB_SCRAPE_KIT_H
#define MULIB_SCRAPE_KIT_H
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <ctype.h>
#include <math.h>
#define MSK_NPOS SIZE_MAX
#define MSK_MAX_BYTES ((size_t)64*1024*1024)
typedef struct { const char *p; size_t n; } msk_view;
typedef struct { char *p; size_t n,cap; } msk_buf;
#ifdef __cplusplus
#define MSK_ZERO_INIT {}
#else
#define MSK_ZERO_INIT {0}
#endif
static inline msk_view msk_span(const char *p,size_t n){msk_view v={p,n};return v;}
static inline msk_view msk_v(const char *s){return msk_span(s,s?strlen(s):0);}
static inline int msk_ws(unsigned char c){return c==' '||c=='\t'||c=='\r'||c=='\n'||c=='\f';}
static inline unsigned char msk_lower(unsigned char c){return c>='A'&&c<='Z'?(unsigned char)(c+32):c;}
static inline int msk_eq(msk_view a,msk_view b){return a.n==b.n&&(!a.n||!memcmp(a.p,b.p,a.n));}
static inline int msk_ieq(msk_view a,msk_view b){if(a.n!=b.n)return 0;for(size_t i=0;i<a.n;i++)if(msk_lower((unsigned char)a.p[i])!=msk_lower((unsigned char)b.p[i]))return 0;return 1;}
static inline msk_view msk_trim(msk_view v){while(v.n&&msk_ws((unsigned char)*v.p)){v.p++;v.n--;}while(v.n&&msk_ws((unsigned char)v.p[v.n-1]))v.n--;return v;}
static inline int msk_hasword(msk_view v,msk_view w){size_t i=0;while(i<v.n){while(i<v.n&&msk_ws((unsigned char)v.p[i]))i++;size_t a=i;while(i<v.n&&!msk_ws((unsigned char)v.p[i]))i++;if(i>a&&msk_eq(msk_span(v.p+a,i-a),w))return 1;}return 0;}
/* Return the existing or grown allocation. Failure preserves the old allocation
 * and its capacity; callers assign the returned pointer only after success. */
static inline void *msk_reserve(void *p,size_t *cap,size_t n,size_t width){
    if(!width||n>MSK_MAX_BYTES/width)return NULL;
    if(n<=*cap)return p;
    size_t max=MSK_MAX_BYTES/width,c=*cap?*cap:8;
    while(c<n){
        if(c>max/2){c=n;break;}
        c*=2;
    }
    if(c>max)c=n;
    void *grown=realloc(p,c*width);
    if(grown)*cap=c;
    return grown;
}
static inline int msk_add(msk_buf *b,const char *p,size_t n){
    if(!b||(!p&&n)||n>=MSK_MAX_BYTES||b->n>MSK_MAX_BYTES-1-n)return 0;
    char *grown=(char *)msk_reserve(b->p,&b->cap,b->n+n+1,1);
    if(!grown)return 0;
    b->p=grown;
    if(n)memcpy(b->p+b->n,p,n);
    b->n+=n;
    b->p[b->n]=0;
    return 1;
}
static inline int msk_put(msk_buf *b,const char *s){return s&&msk_add(b,s,strlen(s));}
static inline void msk_free(msk_buf *b){if(b){msk_buf empty=MSK_ZERO_INIT;free(b->p);*b=empty;}}
static inline char *msk_dup(msk_view v){if(v.n>=MSK_MAX_BYTES||(!v.p&&v.n))return NULL;char *p=(char *)malloc(v.n+1);if(p){if(v.n)memcpy(p,v.p,v.n);p[v.n]=0;}return p;}
static inline uint64_t msk_hash(msk_view v){uint64_t h=UINT64_C(14695981039346656037);for(size_t i=0;i<v.n;i++){h^=(unsigned char)v.p[i];h*=UINT64_C(1099511628211);}return h;}
/* Strict UTF-8: rejects overlong forms, surrogate encodings and invalid continuations. */
static inline int msk_valid_utf8(msk_view v){if(!v.p&&v.n)return 0;for(size_t i=0;i<v.n;){unsigned c=(unsigned char)v.p[i++];if(c<128)continue;unsigned need;uint32_t x,min;if(c>=0xc2&&c<=0xdf){need=1;x=c&31;min=128;}else if(c>=0xe0&&c<=0xef){need=2;x=c&15;min=2048;}else if(c>=0xf0&&c<=0xf4){need=3;x=c&7;min=65536;}else return 0;if(need>v.n-i)return 0;while(need--){unsigned b=(unsigned char)v.p[i++];if((b&0xc0)!=0x80)return 0;x=(x<<6)|(b&63);}if(x<min||x>0x10ffff||(x>=0xd800&&x<=0xdfff))return 0;}return 1;}
static inline int msk_jsonstr(msk_buf *b,msk_view v){if(!msk_valid_utf8(v)||!msk_put(b,"\""))return 0;for(size_t i=0;i<v.n;i++){unsigned char c=(unsigned char)v.p[i];char t[7];if(c=='"'||c=='\\'){t[0]='\\';t[1]=(char)c;if(!msk_add(b,t,2))return 0;}else if(c<32){snprintf(t,sizeof t,"\\u%04x",(unsigned)c);if(!msk_add(b,t,6))return 0;}else if(!msk_add(b,v.p+i,1))return 0;}return msk_put(b,"\"");}
static inline int msk_utf8(msk_buf *b,uint32_t x){char s[4];size_t n;if(!x||x>0x10ffff||(x>=0xd800&&x<=0xdfff))x=0xfffd;if(x<128){s[0]=(char)x;n=1;}else if(x<2048){s[0]=(char)(0xc0|(x>>6));s[1]=(char)(0x80|(x&63));n=2;}else if(x<65536){s[0]=(char)(0xe0|(x>>12));s[1]=(char)(0x80|((x>>6)&63));s[2]=(char)(0x80|(x&63));n=3;}else{s[0]=(char)(0xf0|(x>>18));s[1]=(char)(0x80|((x>>12)&63));s[2]=(char)(0x80|((x>>6)&63));s[3]=(char)(0x80|(x&63));n=4;}return msk_add(b,s,n);}
static inline int msk_decode(msk_buf *b,msk_view v){for(size_t i=0;i<v.n;){if(v.p[i]=='&'){size_t j=i+1;while(j<v.n&&j-i<=16&&v.p[j]!=';'&&!msk_ws((unsigned char)v.p[j])&&v.p[j]!='&')j++;if(j<v.n&&v.p[j]==';'){msk_view e={v.p+i+1,j-i-1};uint32_t x=0;int ok=1;if(msk_eq(e,msk_v("amp")))x='&';else if(msk_eq(e,msk_v("lt")))x='<';else if(msk_eq(e,msk_v("gt")))x='>';else if(msk_eq(e,msk_v("quot")))x='"';else if(msk_eq(e,msk_v("apos")))x='\'';else if(msk_eq(e,msk_v("nbsp")))x=32;else if(e.n>1&&e.p[0]=='#'){size_t k=1;unsigned base=10;if(k<e.n&&(e.p[k]=='x'||e.p[k]=='X')){base=16;k++;}if(k==e.n)ok=0;for(;k<e.n&&ok;k++){unsigned char c=msk_lower((unsigned char)e.p[k]);unsigned d=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:99;if(d>=base||x>(0x10ffff-d)/base)ok=0;else x=x*base+d;}}else ok=0;if(ok){if(!msk_utf8(b,x))return 0;i=j+1;continue;}}}if(!msk_add(b,v.p+i,1))return 0;i++;}return 1;}
/* Parse a conservative HTTP(S) authority. No userinfo, control bytes or backslashes. */
static inline int msk_origin(const char *url,msk_view *scheme,msk_view *authority,msk_view *path){if(!url||strlen(url)>8192)return 0;const char *s=strstr(url,"://");if(!s)return 0;msk_view sc={url,(size_t)(s-url)};if(!msk_ieq(sc,msk_v("http"))&&!msk_ieq(sc,msk_v("https")))return 0;const char *a=s+3,*e=a;while(*e&&*e!='/'&&*e!='?'&&*e!='#')e++;if(e==a)return 0;for(const char *q=url;*q;q++)if((unsigned char)*q<=32||(unsigned char)*q==127||*q=='\\')return 0;for(const char *q=a;q<e;q++)if(*q=='@'||*q=='%')return 0;if(scheme)*scheme=sc;if(authority)*authority=msk_span(a,(size_t)(e-a));if(path)*path=msk_v(e);return 1;}
/* Strip fragment; resolve root-relative, query-relative and path-relative references. */
static inline char *msk_resolve(const char *base,const char *ref){
    if(!ref)return NULL;
    msk_view sc,a,p;
    msk_buf b=MSK_ZERO_INIT,o=MSK_ZERO_INIT;
    if(msk_origin(ref,NULL,NULL,NULL)){
        if(!msk_put(&b,ref))goto fail;
    }else{
        if(!msk_origin(base,&sc,&a,&p))return NULL;
        const char *colon=strchr(ref,':');
        if(colon&&colon<ref+strcspn(ref,"/?#"))return NULL;
        if(!msk_add(&b,sc.p,sc.n)||!msk_put(&b,":"))goto fail;
        if(ref[0]!='/'||ref[1]!='/'){
            if(!msk_put(&b,"//")||!msk_add(&b,a.p,a.n))goto fail;
            if(ref[0]!='/'){
                size_t pn=strcspn(p.p,"?#"),k=pn;
                if(ref[0]!='?'&&ref[0]!='#'&&ref[0]){
                    while(k&&p.p[k-1]!='/')k--;
                }
                if(!msk_add(&b,k?p.p:"/",k?k:1))goto fail;
                if((ref[0]=='#'||!ref[0])&&p.p[pn]=='?'){
                    size_t q=strcspn(p.p+pn,"#");
                    if(!msk_add(&b,p.p+pn,q))goto fail;
                }
            }
        }
        if(!msk_put(&b,ref))goto fail;
    }
    {
        char *fragment=strchr(b.p,'#');
        if(fragment)*fragment=0;
        if(!msk_origin(b.p,NULL,NULL,&p))goto fail;
        size_t pre=(size_t)(p.p-b.p);
        if(!msk_add(&o,b.p,pre))goto fail;
        /* Remove literal dot segments without decoding percent escapes. */
        size_t n=strcspn(p.p,"?"),i=0;
        while(i<n){
            size_t start=i;
            if(p.p[i]=='/')i++;
            while(i<n&&p.p[i]!='/')i++;
            msk_view seg=msk_span(p.p+start,i-start);
            if(msk_eq(seg,msk_v("/."))){
                if(i==n&&!msk_put(&o,"/"))goto fail;
            }else if(msk_eq(seg,msk_v("/.."))){
                while(o.n>pre&&o.p[o.n-1]!='/')o.n--;
                if(o.n>pre)o.n--;
                o.p[o.n]=0;
                if(i==n&&!msk_put(&o,"/"))goto fail;
            }else if(!msk_add(&o,seg.p,seg.n))goto fail;
        }
        if(!msk_put(&o,p.p+n))goto fail;
    }
    msk_free(&b);
    return o.p;
fail:
    msk_free(&o);
    msk_free(&b);
    return NULL;
}
#endif
