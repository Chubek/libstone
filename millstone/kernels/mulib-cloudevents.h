/** @file mulib-cloudevents.h
 * @brief CloudEvents 1.0 JSON structured-mode and batch envelope validation.
 * Define MULIB_IMPL_CLOUDEVENTS and JSON, URI, BASE64 dependencies once.
 * Pure data envelope; no HTTP/Kafka/etc. transport binding. */
#ifndef MULIB_CLOUDEVENTS_H
#define MULIB_CLOUDEVENTS_H
#include "mulib-json.h"
#include "mulib-uri.h"
#include "mulib-base64.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    const mulib_json_t *id, *source, *type, *subject, *time;
    const mulib_json_t *datacontenttype, *dataschema, *data, *data_base64;
} mulib_cloudevents_view;
/* Validate mandatory context attributes and attribute value types, URI/URI
 * reference syntax, RFC3339 timestamps (including leap second syntax), media type syntax, and
 * the mutually exclusive data/data_base64 members. 1/0 success/error; view's
 * JSON nodes borrow event. Extensions support bool, int32, or string;
 * lowercase alphanumeric names beginning with a letter, length <=20.
 * Optional null context attributes are not accepted by this strict profile.
 * No application schema/payload validation or event authenticity claim. */
int mulib_cloudevents_inspect(const mulib_json_t *event,mulib_cloudevents_view *view);
/* Bounded JSON decode plus inspection rejects duplicate top-level keys.
 * Outputs owned event on success. Nested data uses the JSON parser policy. */
int mulib_cloudevents_parse(const char *json,size_t length,size_t limit,
    mulib_json_t **event);
/* Structured JSON batch (array, including empty), every item inspected. */
int mulib_cloudevents_batch(const mulib_json_t *batch,size_t max_events);
/* Decode a validated data_base64 property to a caller buffer. */
int mulib_cloudevents_binary(const mulib_cloudevents_view *view,
    unsigned char *out,size_t cap,size_t *written);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CLOUDEVENTS) && !defined(MULIB_CLOUDEVENTS_IMPLEMENTED)
#define MULIB_CLOUDEVENTS_IMPLEMENTED
#include <math.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_ce_key_(const char *p,size_t n,const char *s)
{ return strlen(s)==n && !memcmp(p,s,n); }
static int mulib_ce_text_(const mulib_json_t *v,int nonempty,const char **p,size_t *n)
{
    size_t len; const char *s=mulib_json_text(v,&len);
    if (!s || (nonempty && !len) || memchr(s,0,len)) return 0;
    /* CloudEvents context strings forbid control characters. */
    for (size_t i=0;i<len;++i) {
        unsigned c=(unsigned char)s[i];
        if (c<32 || c==127 || (c==0xc2 && i+1<len && (unsigned char)s[i+1]>=0x80 &&
            (unsigned char)s[i+1]<=0x9f)) return 0;
    }
    if (p) *p=s;
    if (n) *n=len;
    return 1;
}
static int mulib_ce_number_(const char *s,size_t n)
{
    int v=0;
    for (size_t i=0;i<n;++i) {
        if (s[i]<'0' || s[i]>'9') return -1;
        v=v*10+s[i]-'0';
    }
    return v;
}
static int mulib_ce_time_(const mulib_json_t *v)
{
    const char *s; size_t n,i;
    static const unsigned days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if (!mulib_ce_text_(v,1,&s,&n) || n<20 || s[4]!='-' || s[7]!='-' ||
        (s[10]!='T' && s[10]!='t') || s[13]!=':' || s[16]!=':') return 0;
    int y=mulib_ce_number_(s,4), m=mulib_ce_number_(s+5,2), d=mulib_ce_number_(s+8,2),
        hh=mulib_ce_number_(s+11,2), mm=mulib_ce_number_(s+14,2), ss=mulib_ce_number_(s+17,2);
    if (y<0 || m<1 || m>12 || d<1 || hh<0 || hh>23 || mm<0 || mm>59 || ss<0||ss>60) return 0;
    unsigned md=days[m-1]+(m==2 && y%4==0 && (y%100!=0 || y%400==0));
    if ((unsigned)d>md) return 0;
    i=19;
    if (s[i]=='.') {
        size_t begin=++i;
        while(i<n && s[i]>='0'&&s[i]<='9') ++i;
        if(i==begin||i==n) return 0;
    }
    if (n-i==1 && (s[i]=='Z'||s[i]=='z')) return 1;
    if (n-i!=6 || (s[i]!='+' && s[i]!='-') || s[i+3]!=':') return 0;
    hh=mulib_ce_number_(s+i+1,2); mm=mulib_ce_number_(s+i+4,2);
    return hh>=0&&hh<=23&&mm>=0&&mm<=59;
}
static int mulib_ce_uri_(const mulib_json_t *v,int absolute)
{
    const char *s;size_t n;mulib_uri_t uri;
    return mulib_ce_text_(v,1,&s,&n) && mulib_uri_parse(s,n,&uri) &&
        (!absolute || uri.scheme.length!=0);
}
/* RFC 2045 token syntax, strict ASCII quoted parameters. The parsed
 * media type is metadata only; this does not dispatch a content codec. */
static int mulib_ce_media_token_(unsigned c)
{
    return c>32 && c<127 && c!=92 && !strchr("()<>@,;:\"/[]?=", (int)c);
}
static size_t mulib_ce_media_token_end_(const char *s,size_t n,size_t i)
{
    while(i<n&&mulib_ce_media_token_((unsigned char)s[i]))++i;
    return i;
}
static size_t mulib_ce_media_ws_(const char *s,size_t n,size_t i)
{
    while(i<n&&s[i]==' ')++i;
    return i;
}
static int mulib_ce_media_(const mulib_json_t *v)
{
    const char *s;size_t n,i,j;
    if(!mulib_ce_text_(v,1,&s,&n))return 0;
    i=mulib_ce_media_token_end_(s,n,0);
    if(!i||i==n||s[i++]!='/')return 0;
    j=mulib_ce_media_token_end_(s,n,i);
    if(j==i)return 0;
    i=mulib_ce_media_ws_(s,n,j);
    while(i<n){
        if(s[i++]!=';')return 0;
        i=mulib_ce_media_ws_(s,n,i);
        j=mulib_ce_media_token_end_(s,n,i);
        if(j==i)return 0;
        i=mulib_ce_media_ws_(s,n,j);
        if(i==n||s[i++]!='=')return 0;
        i=mulib_ce_media_ws_(s,n,i);
        if(i==n)return 0;
        if(s[i]=='"'){
            int closed=0;
            ++i;
            while(i<n){
                unsigned c=(unsigned char)s[i++];
                if(c=='"'){closed=1;break;}
                if(c=='\\'){
                    if(i==n)return 0;
                    c=(unsigned char)s[i++];
                }
                if(c<32||c>=127)return 0;
            }
            if(!closed)return 0;
        }else{
            j=mulib_ce_media_token_end_(s,n,i);
            if(j==i)return 0;
            i=j;
        }
        i=mulib_ce_media_ws_(s,n,i);
    }
    return 1;
}
/* Validate canonical padded base64 without allocating the decoded body. */
static int mulib_ce_b64_(const mulib_json_t *v)
{
    size_t n; const char *s=mulib_json_text(v,&n); unsigned last=0;
    if (!s || n%4) return 0;
    size_t pad=n && s[n-1]=='=' ? 1u : 0u;
    if (pad && s[n-2]=='=') ++pad;
    for (size_t i=0;i<n-pad;++i) {
        unsigned c=(unsigned char)s[i];
        if(c>='A'&&c<='Z')last=c-'A';
        else if(c>='a'&&c<='z')last=c-'a'+26;
        else if(c>='0'&&c<='9')last=c-'0'+52;
        else if(c=='+')last=62;
        else if(c=='/')last=63;
        else return 0;
    }
    return pad==2 ? !(last&15u) : pad==1 ? !(last&3u) : 1;
}
int mulib_cloudevents_inspect(const mulib_json_t *e,mulib_cloudevents_view *out)
{
    if (!out || mulib_json_typeof(e)!=MULIB_JSON_OBJECT) return 0;
    mulib_cloudevents_view v;
    const char *s;size_t n;
    if (!mulib_ce_text_(mulib_json_get(e,"specversion"),1,&s,&n) || n!=3 || memcmp(s,"1.0",3)) return 0;
    v.id=mulib_json_get(e,"id");v.source=mulib_json_get(e,"source");v.type=mulib_json_get(e,"type");
    v.subject=mulib_json_get(e,"subject");v.time=mulib_json_get(e,"time");
    v.datacontenttype=mulib_json_get(e,"datacontenttype");v.dataschema=mulib_json_get(e,"dataschema");
    v.data=mulib_json_get(e,"data");v.data_base64=mulib_json_get(e,"data_base64");
    if (!mulib_ce_text_(v.id,1,0,0)||!mulib_ce_text_(v.type,1,0,0)||!mulib_ce_uri_(v.source,0)||
        (v.subject&&!mulib_ce_text_(v.subject,1,0,0))||(v.time&&!mulib_ce_time_(v.time))||
        (v.dataschema&&!mulib_ce_uri_(v.dataschema,1))||
        (v.datacontenttype&&!mulib_ce_media_(v.datacontenttype))||
        (v.data_base64&&(v.data||!mulib_ce_b64_(v.data_base64)))) return 0;
    for(size_t i=0;i<mulib_json_size(e);++i) {
        const char *k=mulib_json_key(e,i,&n);const mulib_json_t *x=mulib_json_at(e,i);
        if(mulib_ce_key_(k,n,"specversion")||mulib_ce_key_(k,n,"id")||mulib_ce_key_(k,n,"source")||
           mulib_ce_key_(k,n,"type")||mulib_ce_key_(k,n,"subject")||mulib_ce_key_(k,n,"time")||
           mulib_ce_key_(k,n,"dataschema")||mulib_ce_key_(k,n,"datacontenttype")||
           mulib_ce_key_(k,n,"data")||mulib_ce_key_(k,n,"data_base64")) continue;
        if(!n||n>20||k[0]<'a'||k[0]>'z') return 0;
        for(size_t j=1;j<n;++j) if(!((k[j]>='a'&&k[j]<='z')||(k[j]>='0'&&k[j]<='9')))return 0;
        switch(mulib_json_typeof(x)) {
        case MULIB_JSON_BOOL: break;
        case MULIB_JSON_STRING: if(!mulib_ce_text_(x,0,0,0))return 0;break;
        case MULIB_JSON_NUMBER: {
            double d=mulib_json_numeric(x);
            if(!isfinite(d)||d<INT32_MIN||d>INT32_MAX||d!=(double)(int32_t)d)return 0;
            break;
        }
        default: return 0;
        }
    }
    *out=v;return 1;
}
int mulib_cloudevents_parse(const char *p,size_t n,size_t max,mulib_json_t **out)
{
    if(!max)max=16u*1024u*1024u;
    if(!out||n>max)return 0;
    mulib_json_t *v=mulib_json_parse(p,n,0);mulib_cloudevents_view view;
    if(!v||!mulib_cloudevents_inspect(v,&view)){mulib_json_destroy(v);return 0;}
    /* JSON parser stores the last duplicate value. Count top-level member
     * delimiters to reject ambiguous duplicate context/data property names
     * in the structured event, while leaving its application payload to
     * the caller's JSON policy. Syntax has already been parsed. */
    size_t depth=0, members=0;
    int quoted=0;
    for(size_t i=0;i<n;++i){
        if(quoted && p[i]=='\\'){++i;continue;}
        if(p[i]=='"'){quoted=!quoted;continue;}
        if(quoted)continue;
        if(p[i]=='{'||p[i]=='[')++depth;
        else if(p[i]=='}'||p[i]==']')--depth;
        else if(p[i]==':'&&depth==1)++members;
    }
    if(members!=mulib_json_size(v)){mulib_json_destroy(v);return 0;}
    *out=v;return 1;
}
int mulib_cloudevents_batch(const mulib_json_t *v,size_t max)
{
    if(!max)max=1024;
    if(mulib_json_typeof(v)!=MULIB_JSON_ARRAY||mulib_json_size(v)>max)return 0;
    mulib_cloudevents_view view;
    for(size_t i=0;i<mulib_json_size(v);++i)if(!mulib_cloudevents_inspect(mulib_json_at(v,i),&view))return 0;
    return 1;
}
int mulib_cloudevents_binary(const mulib_cloudevents_view *v,unsigned char *out,size_t cap,size_t *w)
{
    size_t n;
    const char *s=v?mulib_json_text(v->data_base64,&n):NULL;
    return s && mulib_ce_b64_(v->data_base64) && mulib_base64_decode(s,n,out,cap,w);
}
#ifdef __cplusplus
}
#endif
#endif
