/** @file mulib-remoteexec.h
 * @brief Versioned remote-execution messages and bounded action request codec.
 * Define MULIB_IMPL_REMOTEEXEC in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_REMOTEEXEC_H
#define MULIB_REMOTEEXEC_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-ipc-framed.h"
#include "mulib-actioncache.h"
#include "mulib-resourcebudget.h"
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_REMOTEEXEC_HEADER 32u
#define MULIB_REMOTEEXEC_MAX_FRAME (64u*1024u*1024u)
typedef enum {
    MULIB_REX_HELLO=1,MULIB_REX_HAVE,MULIB_REX_BLOB,MULIB_REX_TREE,MULIB_REX_SUBMIT,
    MULIB_REX_ACCEPT,MULIB_REX_STDOUT,MULIB_REX_STDERR,MULIB_REX_RESULT,MULIB_REX_CANCEL,
    MULIB_REX_PING,MULIB_REX_PONG,MULIB_REX_ERROR
} mulib_remoteexec_kind;
typedef struct mulib_remoteexec_message { mulib_remoteexec_kind kind; uint64_t job,fence; const unsigned char *payload; size_t length; } mulib_remoteexec_message;
typedef struct mulib_remoteexec_request {
    mulib_action_spec action; mulib_resource_amount resources; uint64_t timeout_ms;
} mulib_remoteexec_request;
typedef struct mulib_remoteexec_result { int32_t exit_code,signal_number; unsigned char artifact[32]; } mulib_remoteexec_result;
int mulib_remoteexec_encode(const mulib_remoteexec_message *,void *buffer,size_t cap,size_t *written);
int mulib_remoteexec_decode(mulib_remoteexec_message *,const void *bytes,size_t n);
int mulib_remoteexec_send(mulib_ipc_framed_t *,const mulib_remoteexec_message *,void *scratch,size_t cap,int64_t deadline);
int mulib_remoteexec_receive(mulib_ipc_framed_t *,mulib_remoteexec_message *,void *scratch,size_t cap,int64_t deadline);
int mulib_remoteexec_request_encode(const mulib_remoteexec_request *,void *buffer,size_t cap,size_t *written);
/* Decoded request owns all strings; release only decoded request with free(). */
int mulib_remoteexec_request_decode(mulib_remoteexec_request *,const void *,size_t);
void mulib_remoteexec_request_free(mulib_remoteexec_request *);
/* Blob payloads carry a digest and raw bytes; decode verifies SHA-256. */
int mulib_remoteexec_blob_encode(const void *,size_t,void *,size_t,size_t *);
int mulib_remoteexec_blob_decode(const void *,size_t,unsigned char digest[32],const unsigned char **bytes,size_t *);
int mulib_remoteexec_result_encode(const mulib_remoteexec_result *,unsigned char out[40]);
int mulib_remoteexec_result_decode(mulib_remoteexec_result *,const void *,size_t);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_REMOTEEXEC) && !defined(MULIB_REMOTEEXEC_IMPLEMENTED)
#define MULIB_REMOTEEXEC_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include "detail/mulib-remote-core.h"
#include <stdlib.h>
static int mulib_rex_valid_(const mulib_remoteexec_message *m){
    if(!m||m->kind<MULIB_REX_HELLO||m->kind>MULIB_REX_ERROR||m->length>MULIB_REMOTEEXEC_MAX_FRAME-MULIB_REMOTEEXEC_HEADER||(!m->payload&&m->length))return 0;
    if(m->kind>=MULIB_REX_SUBMIT&&m->kind<=MULIB_REX_CANCEL)return m->job&&m->fence;
    if(m->kind==MULIB_REX_HELLO||m->kind==MULIB_REX_PING||m->kind==MULIB_REX_PONG)return !m->job&&!m->fence;
    return (!!m->job)==(!!m->fence);
}
int mulib_remoteexec_encode(const mulib_remoteexec_message *m,void *buf,size_t cap,size_t *written){
    if(!mulib_rex_valid_(m)||!buf||!written)return -EINVAL;
    if(cap<MULIB_REMOTEEXEC_HEADER+m->length)return -ENOSPC;
    unsigned char *p=buf;memmove(p+MULIB_REMOTEEXEC_HEADER,m->payload?m->payload:p,m->length);
    memcpy(p,"MREX",4);p[4]=1;p[5]=(unsigned char)m->kind;p[6]=p[7]=0;mulib_rc_u64_(p+8,m->job);mulib_rc_u64_(p+16,m->fence);mulib_rc_u32_(p+24,(uint32_t)m->length);memset(p+28,0,4);
    *written=MULIB_REMOTEEXEC_HEADER+m->length;return 0;
}
int mulib_remoteexec_decode(mulib_remoteexec_message *out,const void *bytes,size_t n){
    if(!out||!bytes||n<MULIB_REMOTEEXEC_HEADER||n>MULIB_REMOTEEXEC_MAX_FRAME)return -EINVAL;
    const unsigned char *p=bytes;if(memcmp(p,"MREX",4)||p[4]!=1||p[6]||p[7]||mulib_rc_get32_(p+28)||mulib_rc_get32_(p+24)!=n-MULIB_REMOTEEXEC_HEADER)return -EPROTO;
    mulib_remoteexec_message m;m.kind=(mulib_remoteexec_kind)p[5];m.job=mulib_rc_get64_(p+8);m.fence=mulib_rc_get64_(p+16);m.payload=p+MULIB_REMOTEEXEC_HEADER;m.length=n-MULIB_REMOTEEXEC_HEADER;
    if(!mulib_rex_valid_(&m))return -EPROTO;
    *out=m;return 0;
}
int mulib_remoteexec_send(mulib_ipc_framed_t *s,const mulib_remoteexec_message *m,void *buf,size_t cap,int64_t end){
    size_t n=0;int rc=mulib_remoteexec_encode(m,buf,cap,&n);return rc?rc:mulib_ipc_send(s,buf,n,end);
}
int mulib_remoteexec_receive(mulib_ipc_framed_t *s,mulib_remoteexec_message *m,void *buf,size_t cap,int64_t end){
    size_t n=0;int rc=mulib_ipc_receive(s,buf,cap,&n,end);if(rc)return rc;rc=mulib_remoteexec_decode(m,buf,n);if(rc)s->poisoned=1;return rc;
}
static int mulib_rex_putstr_(unsigned char **p,size_t *cap,const char *s){
    size_t n=strlen(s);if(n>65536||*cap<4+n)return -ENOSPC;
    mulib_rc_u32_(*p,(uint32_t)n);memcpy(*p+4,s,n);*p+=4+n;*cap-=4+n;return 0;
}
int mulib_remoteexec_request_encode(const mulib_remoteexec_request *r,void *buf,size_t cap,size_t *written){
    unsigned char key[32];if(!r||!buf||!written||!r->timeout_ms||!r->resources.slots||mulib_action_key(&r->action,key))return -EINVAL;
    if(cap<104)return -ENOSPC;
    unsigned char *p=buf;memcpy(p,r->action.toolchain,32);memcpy(p+32,r->action.inputs,32);mulib_rc_u64_(p+64,r->timeout_ms);mulib_rc_u32_(p+72,r->resources.slots);
    mulib_rc_u64_(p+76,r->resources.memory);mulib_rc_u64_(p+84,r->resources.scratch);
    mulib_rc_u32_(p+92,(uint32_t)r->action.argc);mulib_rc_u32_(p+96,(uint32_t)r->action.envc);mulib_rc_u32_(p+100,(uint32_t)r->action.outputc);
    p+=104;cap-=104;int rc=mulib_rex_putstr_(&p,&cap,r->action.cwd);
    const char *const *lists[]={r->action.argv,r->action.env,r->action.outputs};size_t counts[]={r->action.argc,r->action.envc,r->action.outputc};
    for(size_t j=0;j<3&&!rc;++j)for(size_t i=0;i<counts[j]&&!rc;++i)rc=mulib_rex_putstr_(&p,&cap,lists[j][i]);
    if(!rc){size_t n=(size_t)(p-(unsigned char *)buf);if(n>MULIB_REMOTEEXEC_MAX_FRAME-MULIB_REMOTEEXEC_HEADER)return -EFBIG;*written=n;}return rc;
}
static int mulib_rex_getstr_(const unsigned char **p,size_t *cap,char **out){
    if(*cap<4)return -EPROTO;
    size_t n=mulib_rc_get32_(*p);*p+=4;*cap-=4;
    if(n>65536||n>*cap||memchr(*p,0,n))return -EPROTO;
    char *s=malloc(n+1);if(!s)return -ENOMEM;memcpy(s,*p,n);s[n]=0;*p+=n;*cap-=n;*out=s;return 0;
}
void mulib_remoteexec_request_free(mulib_remoteexec_request *r){
    if(!r)return;
    const char *const *lists[]={r->action.argv,r->action.env,r->action.outputs};size_t counts[]={r->action.argc,r->action.envc,r->action.outputc};
    free((void *)r->action.cwd);
    for(size_t j=0;j<3;++j)if(lists[j]){for(size_t i=0;i<counts[j];++i)free((void *)lists[j][i]);free((void *)lists[j]);}
    memset(r,0,sizeof *r);
}
int mulib_remoteexec_request_decode(mulib_remoteexec_request *out,const void *bytes,size_t n){
    if(!out||!bytes||n<104||n>MULIB_REMOTEEXEC_MAX_FRAME-MULIB_REMOTEEXEC_HEADER)return -EINVAL;
    const unsigned char *p=bytes;mulib_remoteexec_request r;memset(&r,0,sizeof r);
    memcpy(r.action.toolchain,p,32);memcpy(r.action.inputs,p+32,32);r.timeout_ms=mulib_rc_get64_(p+64);r.resources.slots=mulib_rc_get32_(p+72);r.resources.memory=mulib_rc_get64_(p+76);r.resources.scratch=mulib_rc_get64_(p+84);
    r.action.argc=mulib_rc_get32_(p+92);r.action.envc=mulib_rc_get32_(p+96);r.action.outputc=mulib_rc_get32_(p+100);
    if(!r.timeout_ms||!r.resources.slots||!r.action.argc||!r.action.outputc||r.action.argc>4096||r.action.envc>4096||r.action.outputc>4096)return -EPROTO;
    p+=104;n-=104;char *cwd=NULL;int rc=mulib_rex_getstr_(&p,&n,&cwd);r.action.cwd=cwd;
    const char *const **lists[]={&r.action.argv,&r.action.env,&r.action.outputs};size_t counts[]={r.action.argc,r.action.envc,r.action.outputc};
    for(size_t j=0;j<3&&!rc;++j){
        char **list=calloc(counts[j]+1,sizeof *list);if(!list){rc=-ENOMEM;break;}
        *lists[j]=(const char *const *)list;
        for(size_t i=0;i<counts[j]&&!rc;++i)rc=mulib_rex_getstr_(&p,&n,list+i);
    }
    unsigned char key[32];if(!rc&&(n||mulib_action_key(&r.action,key)))rc=-EPROTO;
    if(rc){mulib_remoteexec_request_free(&r);return rc;}*out=r;return 0;
}
int mulib_remoteexec_blob_encode(const void *bytes,size_t n,void *buffer,size_t cap,size_t *written){
    if((!bytes&&n)||!buffer||!written||n>MULIB_REMOTEEXEC_MAX_FRAME-MULIB_REMOTEEXEC_HEADER-32)return -EINVAL;
    if(cap<32+n)return -ENOSPC;
    unsigned char hash[32];if(!mulib_sha256(bytes,n,hash))return -EIO;
    unsigned char *p=buffer;if(n)memmove(p+32,bytes,n);memcpy(p,hash,32);*written=n+32;return 0;
}
int mulib_remoteexec_blob_decode(const void *buffer,size_t n,unsigned char digest[32],const unsigned char **bytes,size_t *length){
    if(!buffer||!digest||!bytes||!length||n<32||n>MULIB_REMOTEEXEC_MAX_FRAME-MULIB_REMOTEEXEC_HEADER)return -EINVAL;
    const unsigned char *p=buffer;unsigned char hash[32];if(!mulib_sha256(p+32,n-32,hash)||memcmp(hash,p,32))return -EBADMSG;
    memcpy(digest,hash,32);*bytes=p+32;*length=n-32;return 0;
}
int mulib_remoteexec_result_encode(const mulib_remoteexec_result *r,unsigned char out[40]){
    if(!r||!out||r->exit_code<0||r->exit_code>255||r->signal_number<0||r->signal_number>255||(r->exit_code&&r->signal_number))return -EINVAL;
    mulib_rc_u32_(out,(uint32_t)r->exit_code);mulib_rc_u32_(out+4,(uint32_t)r->signal_number);memcpy(out+8,r->artifact,32);return 0;
}
int mulib_remoteexec_result_decode(mulib_remoteexec_result *out,const void *bytes,size_t n){
    if(!out||!bytes||n!=40)return -EINVAL;
    const unsigned char *p=bytes;uint32_t code=mulib_rc_get32_(p),sig=mulib_rc_get32_(p+4);if(code>255||sig>255||(code&&sig))return -EPROTO;
    mulib_remoteexec_result r;r.exit_code=(int32_t)code;r.signal_number=(int32_t)sig;memcpy(r.artifact,p+8,32);*out=r;return 0;
}
#endif
