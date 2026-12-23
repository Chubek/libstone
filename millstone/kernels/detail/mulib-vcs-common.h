/* Internal Git format utilities. */
#ifndef MULIB_VCS_COMMON_H
#define MULIB_VCS_COMMON_H
#include "../mulib-buffer.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
typedef struct { const unsigned char *data; size_t length; } mulib_vcs_span;
static inline uint32_t mv_be32(const unsigned char *p) {
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}
static inline uint64_t mv_be64(const unsigned char *p) {
    return (uint64_t)mv_be32(p)<<32 | mv_be32(p+4);
}
static inline int mv_put32(mulib_buffer_t *b, uint32_t v) {
    unsigned char p[4]={(unsigned char)(v>>24),(unsigned char)(v>>16),(unsigned char)(v>>8),(unsigned char)v};
    return mulib_buffer_append(b,p,4);
}
static inline int mv_put64(mulib_buffer_t *b,uint64_t v) {
    return mv_put32(b,(uint32_t)(v>>32)) && mv_put32(b,(uint32_t)v);
}
static inline int mv_byte(mulib_buffer_t *b,unsigned v) {
    unsigned char c=(unsigned char)v; return mulib_buffer_append(b,&c,1);
}
static inline int mv_append(mulib_buffer_t *b,const char *s) {
    return mulib_buffer_append(b,s,strlen(s));
}
static inline int mv_finish(mulib_buffer_t *out,mulib_buffer_t *tmp,int ok) {
    if(ok) ok=mulib_buffer_append(out,tmp->data,tmp->length);
    mulib_buffer_free(tmp); return ok;
}
static inline int mv_varint(const unsigned char *p,size_t n,size_t *pos,uint64_t *v) {
    uint64_t x=0; unsigned shift=0;
    while(*pos<n && shift<64) {
        unsigned b=p[(*pos)++]; if((uint64_t)(b&127)>UINT64_MAX>>shift) return 0;
        x|=(uint64_t)(b&127)<<shift;
        if(!(b&128)){*v=x;return 1;} shift+=7;
    } return 0;
}
static inline int mv_putvar(mulib_buffer_t *b,uint64_t x) {
    do {unsigned char c=(unsigned char)(x&127); x>>=7; if(!mv_byte(b,c|(x?128:0)))return 0;}while(x);return 1;
}
static inline int mv_decimal(const unsigned char *p,size_t n,uint64_t *v) {
    uint64_t x=0; if(!n)return 0; for(size_t i=0;i<n;i++){
        if(p[i]<'0'||p[i]>'9'||x>(UINT64_MAX-(p[i]-'0'))/10)return 0;
        x=x*10+p[i]-'0';
    } *v=x;return 1;
}
static inline int mv_path_component(const char *p,size_t n) {
    return n && !(n==1 && p[0]=='.') && !(n==2 && !memcmp(p,"..",2)) &&
      !(n==4 && p[0]=='.' && (p[1]=='g'||p[1]=='G') && (p[2]=='i'||p[2]=='I') && (p[3]=='t'||p[3]=='T')) &&
      !memchr(p,'/',n) && !memchr(p,0,n) && !memchr(p,'\\',n);
}
static inline int mv_relpath(const char *p) {
    if(!p||!*p)return 0;
    for(;;){const char *q=strchr(p,'/');size_t n=q?(size_t)(q-p):strlen(p);
        if(!mv_path_component(p,n))return 0;
        if(!q)return 1;
        p=q+1;
    }
}
static inline char *mv_join(const char *a,const char *b) {
    if(!a||!b)return NULL;
    size_t x=strlen(a),y=strlen(b);
    if(y>SIZE_MAX-2 || x>SIZE_MAX-y-2)return NULL;
    char *p=(char *)malloc(x+y+2);
    if(p){memcpy(p,a,x);p[x]='/';memcpy(p+x+1,b,y+1);} return p;
}
#endif
