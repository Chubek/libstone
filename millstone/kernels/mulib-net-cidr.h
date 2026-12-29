/** @file mulib-net-cidr.h
 * @brief IPv4/IPv6 CIDR parsing, normalization, membership and containment.
 * Define MULIB_IMPL_NET_CIDR in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_NET_CIDR_H
#define MULIB_NET_CIDR_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_net_cidr { uint8_t address[16],family,prefix; } mulib_net_cidr;
int mulib_net_cidr_parse(mulib_net_cidr *,const char *text);
int mulib_net_cidr_format(const mulib_net_cidr *,char *out,size_t cap);
int mulib_net_cidr_contains(const mulib_net_cidr *,const char *numeric_address);
int mulib_net_cidr_covers(const mulib_net_cidr *,const mulib_net_cidr *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NET_CIDR) && !defined(MULIB_NET_CIDR_IMPLEMENTED)
#define MULIB_NET_CIDR_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
#include <stdio.h>
static unsigned mulib_net_cidr_size_(const mulib_net_cidr *n){return n&&n->family==4?4:n&&n->family==6?16:0;}
static int mulib_net_cidr_match_(const uint8_t *a,const uint8_t *b,unsigned bits){
    unsigned bytes=bits/8,rest=bits%8;if(memcmp(a,b,bytes))return 0;
    return !rest||!((a[bytes]^b[bytes])&(0xffu<<(8-rest)));
}
int mulib_net_cidr_parse(mulib_net_cidr *out,const char *s){
    if(!out||!s)return -EINVAL;
    const char *slash=strchr(s,'/');if(!slash||slash==s||!slash[1]||(size_t)(slash-s)>=INET6_ADDRSTRLEN)return -EINVAL;
    char address[INET6_ADDRSTRLEN];memcpy(address,s,(size_t)(slash-s));address[slash-s]=0;
    mulib_net_cidr n;memset(&n,0,sizeof n);
    if(inet_pton(AF_INET,address,n.address)==1)n.family=4;else if(inet_pton(AF_INET6,address,n.address)==1)n.family=6;else return -EINVAL;
    if(strlen(slash+1)>3)return -EINVAL;
    unsigned bits=0;for(const char *p=slash+1;*p;++p){if(*p<'0'||*p>'9'||bits>128)return -EINVAL;bits=bits*10+(unsigned)(*p-'0');}
    unsigned bytes=mulib_net_cidr_size_(&n);if(bits>bytes*8)return -EINVAL;n.prefix=(uint8_t)bits;
    for(unsigned i=bits;i<bytes*8;++i)n.address[i/8]&=(uint8_t)~(1u<<(7-i%8));
    *out=n;return 0;
}
int mulib_net_cidr_format(const mulib_net_cidr *n,char *out,size_t cap){
    unsigned bytes=mulib_net_cidr_size_(n);if(!bytes||n->prefix>bytes*8||!out||!cap)return -EINVAL;
    char text[INET6_ADDRSTRLEN];if(!inet_ntop(bytes==4?AF_INET:AF_INET6,n->address,text,sizeof text))return -errno;
    int k=snprintf(out,cap,"%s/%u",text,(unsigned)n->prefix);return k<0||(size_t)k>=cap?-ENOSPC:0;
}
int mulib_net_cidr_contains(const mulib_net_cidr *n,const char *address){
    unsigned bytes=mulib_net_cidr_size_(n);uint8_t a[16];return bytes&&n->prefix<=bytes*8&&address&&inet_pton(bytes==4?AF_INET:AF_INET6,address,a)==1&&mulib_net_cidr_match_(n->address,a,n->prefix);
}
int mulib_net_cidr_covers(const mulib_net_cidr *a,const mulib_net_cidr *b){
    unsigned bytes=mulib_net_cidr_size_(a);return bytes&&mulib_net_cidr_size_(b)==bytes&&b->prefix<=bytes*8&&a->prefix<=b->prefix&&mulib_net_cidr_match_(a->address,b->address,a->prefix);
}
#endif
