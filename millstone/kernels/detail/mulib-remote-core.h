#ifndef MULIB_REMOTE_CORE_DETAIL_H
#define MULIB_REMOTE_CORE_DETAIL_H
#include "../mulib-sha.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>
/* Shared canonical wire and SHA-256 helpers. */
static inline void mulib_rc_u32_(unsigned char *p,uint32_t n){for(unsigned i=0;i<4;++i)p[3-i]=(unsigned char)(n>>(8*i));}
static inline uint32_t mulib_rc_get32_(const unsigned char *p){uint32_t n=0;for(unsigned i=0;i<4;++i)n=(n<<8)|p[i];return n;}
static inline void mulib_rc_u64_(unsigned char *p,uint64_t n){for(unsigned i=0;i<8;++i)p[7-i]=(unsigned char)(n>>(8*i));}
static inline uint64_t mulib_rc_get64_(const unsigned char *p){uint64_t n=0;for(unsigned i=0;i<8;++i)n=(n<<8)|p[i];return n;}
static inline void mulib_rc_hex_(const unsigned char *digest,char out[65]){
    static const char digits[]="0123456789abcdef";
    for(size_t i=0;i<32;++i){out[2*i]=digits[digest[i]>>4];out[2*i+1]=digits[digest[i]&15];}out[64]=0;
}
static inline int mulib_rc_hash_field_(mulib_sha_ctx *ctx,const void *data,size_t n){
    unsigned char b[8];mulib_rc_u64_(b,(uint64_t)n);
    return mulib_sha_update(ctx,b,8)&&mulib_sha_update(ctx,data,n);
}
/* Canonical slash-separated relative paths; no traversal, backslash, controls. */
static inline int mulib_rc_path_(const char *s){
    if(!s||!*s||strlen(s)>4096)return 0;
    const char *start=s;
    for(const char *p=s;;++p){
        if(*p=='/'||!*p){size_t n=(size_t)(p-start);if(!n||n>255||(n==1&&start[0]=='.')||(n==2&&start[0]=='.'&&start[1]=='.'))return 0;if(!*p)return 1;start=p+1;}
        else if((unsigned char)*p<32||*p=='\\'||(unsigned char)*p==127)return 0;
    }
}
#endif
