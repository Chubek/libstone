/** @file mulib-jsonrpc-envelope.h
 * @brief Transport-independent JSON-RPC 2.0 message inspection/batches
 * and request/response ID correlation. Define MULIB_IMPL_JSONRPC_ENVELOPE.
 * Requires MULIB_IMPL_JSON and its transitive dependencies. */
#ifndef MULIB_JSONRPC_PUBLIC_ENVELOPE_H
#define MULIB_JSONRPC_PUBLIC_ENVELOPE_H
#include "mulib-json.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    MULIB_JSONRPC_REQUEST=1, MULIB_JSONRPC_NOTIFICATION=2,
    MULIB_JSONRPC_RESULT=3, MULIB_JSONRPC_ERROR=4
} mulib_jsonrpc_message_kind;
typedef struct {
    mulib_jsonrpc_message_kind kind;
    const mulib_json_t *id,*method,*params,*result,*error;
} mulib_jsonrpc_message;
/* Borrow nodes from one validated object; strict method names are nonempty
 * (reserved rpc.* allowed for system methods), params must be structured.
 * Numeric IDs must be finite; error object code must be a finite integer.
 * Outputs untouched on failure. */
int mulib_jsonrpc_message_inspect(const mulib_json_t *obj,mulib_jsonrpc_message *out);
/* Accept single message or a nonempty bounded batch. request_side specifies
 * whether requests/notifications (nonzero) or results/errors (zero) are expected. */
int mulib_jsonrpc_message_batch(const mulib_json_t *obj,int request_side,size_t max_items);
/* Compare one call and reply by ID. Never matches notifications. Numeric IDs
 * match by exact JSON double value, so use string IDs for arbitrary precision. */
int mulib_jsonrpc_message_matches(const mulib_jsonrpc_message *call,
    const mulib_jsonrpc_message *reply);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_JSONRPC_ENVELOPE) && !defined(MULIB_JSONRPC_PUBLIC_ENVELOPE_IMPLEMENTED)
#define MULIB_JSONRPC_PUBLIC_ENVELOPE_IMPLEMENTED
#include <math.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
static int mulib_jsonrpc_public_id_(const mulib_json_t *v)
{
    if(!v)return 0;
    mulib_json_type t=mulib_json_typeof(v);
    return t==MULIB_JSON_NULL||t==MULIB_JSON_STRING||
        (t==MULIB_JSON_NUMBER&&isfinite(mulib_json_numeric(v)));
}
int mulib_jsonrpc_message_inspect(const mulib_json_t *v,mulib_jsonrpc_message *out)
{
    if(!out||mulib_json_typeof(v)!=MULIB_JSON_OBJECT)return 0;
    size_t n;const char *s=mulib_json_text(mulib_json_get(v,"jsonrpc"),&n);
    if(!s||n!=3||memcmp(s,"2.0",3))return 0;
    mulib_jsonrpc_message x;
    x.id=mulib_json_get(v,"id");x.method=mulib_json_get(v,"method");x.params=mulib_json_get(v,"params");
    x.result=mulib_json_get(v,"result");x.error=mulib_json_get(v,"error");
    if(x.method) {
        s=mulib_json_text(x.method,&n);
        if(!s||!n||memchr(s,0,n)||x.result||x.error||
            (x.id&&!mulib_jsonrpc_public_id_(x.id))||
            (x.params&&mulib_json_typeof(x.params)!=MULIB_JSON_OBJECT&&mulib_json_typeof(x.params)!=MULIB_JSON_ARRAY))return 0;
        x.kind=x.id?MULIB_JSONRPC_REQUEST:MULIB_JSONRPC_NOTIFICATION;
    } else {
        if(x.params||!mulib_jsonrpc_public_id_(x.id)||((x.result!=NULL)==(x.error!=NULL)))return 0;
        if(x.error) {
            if(mulib_json_typeof(x.error)!=MULIB_JSON_OBJECT)return 0;
            const mulib_json_t *code=mulib_json_get(x.error,"code");
            const mulib_json_t *message=mulib_json_get(x.error,"message");
            if(mulib_json_typeof(code)!=MULIB_JSON_NUMBER||mulib_json_typeof(message)!=MULIB_JSON_STRING)return 0;
            double d=mulib_json_numeric(code);
            if(!isfinite(d)||trunc(d)!=d)return 0;
            x.kind=MULIB_JSONRPC_ERROR;
        }else x.kind=MULIB_JSONRPC_RESULT;
    }
    *out=x;return 1;
}
int mulib_jsonrpc_message_batch(const mulib_json_t *v,int call,size_t max)
{
    if(!max)max=1024;
    mulib_jsonrpc_message x;
    if(mulib_json_typeof(v)!=MULIB_JSON_ARRAY)
        return mulib_jsonrpc_message_inspect(v,&x)&&((x.kind<=MULIB_JSONRPC_NOTIFICATION)==!!call);
    size_t n=mulib_json_size(v);
    if(!n||n>max)return 0;
    for(size_t i=0;i<n;++i)
        if(!mulib_jsonrpc_message_inspect(mulib_json_at(v,i),&x)||
           ((x.kind<=MULIB_JSONRPC_NOTIFICATION)!=!!call))return 0;
    return 1;
}
int mulib_jsonrpc_message_matches(const mulib_jsonrpc_message *call,const mulib_jsonrpc_message *reply)
{
    if(!call||!reply||call->kind!=MULIB_JSONRPC_REQUEST||
        (reply->kind!=MULIB_JSONRPC_RESULT&&reply->kind!=MULIB_JSONRPC_ERROR)||
        !mulib_jsonrpc_public_id_(call->id)||!mulib_jsonrpc_public_id_(reply->id))return 0;
    mulib_json_type t=mulib_json_typeof(call->id);
    if(t!=mulib_json_typeof(reply->id))return 0;
    if(t==MULIB_JSON_NULL)return 1;
    if(t==MULIB_JSON_NUMBER)return mulib_json_numeric(call->id)==mulib_json_numeric(reply->id);
    size_t a,b;const char *s=mulib_json_text(call->id,&a),*r=mulib_json_text(reply->id,&b);
    return a==b&&!memcmp(s,r,a);
}
#ifdef __cplusplus
}
#endif
#endif
