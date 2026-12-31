#ifndef MULIB_DISTRO_CORE_H
#define MULIB_DISTRO_CORE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
typedef struct {const unsigned char *p; size_t n;} mulib_distro_view;
typedef struct {size_t from,to;} mulib_distro_edge;
typedef int (*mulib_distro_sink)(void *,const void *,size_t);
static inline int mulib_distro_u64(const char *s,size_t n,unsigned radix,uint64_t *out) {
    if(!s||!n||!out||radix<2||radix>16)return 0;
    uint64_t v=0;
    for(size_t i=0;i<n;i++){
        unsigned c=(unsigned char)s[i],d=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:99;
        if(d>=radix||v>(UINT64_MAX-d)/radix)return 0;
        v=v*radix+d;
    }
    *out=v;return 1;
}
static inline uint64_t mulib_distro_le(const unsigned char *p,size_t n) {
    uint64_t v=0;for(size_t i=n;i;i--)v=(v<<8)|p[i-1];return v;
}
static inline uint64_t mulib_distro_be(const unsigned char *p,size_t n) {
    uint64_t v=0;for(size_t i=0;i<n;i++)v=(v<<8)|p[i];return v;
}
static inline void mulib_distro_putle(unsigned char *p,uint64_t v,size_t n) {
    for(size_t i=0;i<n;i++){p[i]=(unsigned char)v;v>>=8;}
}
static inline int mulib_distro_range(uint64_t off,uint64_t len,size_t n) {
    return off<=n&&len<=n-off;
}
static inline int mulib_distro_relpath(const char *p) {
    if(!p||!*p||*p=='/')return 0;
    for(const unsigned char *q=(const unsigned char *)p;*q;q++)
        if(*q<32||*q==127||*q=='\\'||*q==':')return 0;
    while(*p){
        size_t n=strcspn(p,"/");
        if(!n||(n==1&&p[0]=='.')||(n==2&&p[0]=='.'&&p[1]=='.'))return 0;
        if(!p[n])return 1;
        p+=n+1;
    }
    return 0;
}
static inline int mulib_distro_topo(size_t n,const mulib_distro_edge *e,size_t m,size_t *order,size_t *degree) {
    if((m&&!e)||!order||!degree)return 0;
    for(size_t i=0;i<n;i++)degree[i]=0;
    for(size_t i=0;i<m;i++){
        if(e[i].from>=n||e[i].to>=n||degree[e[i].to]==SIZE_MAX)return 0;
        degree[e[i].to]++;
    }
    for(size_t k=0;k<n;k++){
        size_t i=0;while(i<n&&degree[i]!=0)i++;
        if(i==n)return 0;
        order[k]=i;degree[i]=SIZE_MAX;
        for(size_t j=0;j<m;j++)if(e[j].from==i)degree[e[j].to]--;
    }
    return 1;
}
static inline uint32_t mulib_distro_crc32(const void *p,size_t n) {
    const unsigned char *b=(const unsigned char *)p;
    uint32_t c=UINT32_MAX;
    for(size_t i=0;i<n;i++){c^=b[i];for(unsigned j=0;j<8;j++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);}
    return ~c;
}
static inline int mulib_distro_digest_eq(const unsigned char a[32],const unsigned char b[32]) {
    unsigned v=0;for(size_t i=0;i<32;i++)v|=a[i]^b[i];return v==0;
}
typedef struct {const unsigned char *p;size_t n;unsigned cls,le;uint64_t phoff;size_t phents,phnum;} mulib_distro_elf;
static inline uint64_t mulib_distro_elf_read(const mulib_distro_elf *e,const unsigned char *p,size_t n){return e->le?mulib_distro_le(p,n):mulib_distro_be(p,n);}
static inline int mulib_distro_elf_open(const unsigned char *p,size_t n,mulib_distro_elf *e){
 if(!p||!e||n<52||memcmp(p,"\177ELF",4)||(p[4]!=1&&p[4]!=2)||(p[5]!=1&&p[5]!=2)||p[6]!=1)return 0;
 e->p=p;e->n=n;e->cls=p[4];e->le=p[5]==1;size_t q=e->cls==2?32:28;if(e->cls==2&&n<64)return 0;
 e->phoff=mulib_distro_elf_read(e,p+q,e->cls==2?8:4);q=e->cls==2?54:42;e->phents=(size_t)mulib_distro_elf_read(e,p+q,2);e->phnum=(size_t)mulib_distro_elf_read(e,p+q+2,2);
 return (!e->phnum||e->phents>=(e->cls==2?56u:32u))&&mulib_distro_range(e->phoff,(uint64_t)e->phents*e->phnum,n);
}
static inline int mulib_distro_elf_ph(const mulib_distro_elf *e,size_t i,uint64_t *type,uint64_t *off,uint64_t *va,uint64_t *size){
 if(i>=e->phnum)return 0;
 const unsigned char *p=e->p+(size_t)e->phoff+i*e->phents;unsigned wide=e->cls==2;size_t w=wide?8:4;
 *type=mulib_distro_elf_read(e,p,4);*off=mulib_distro_elf_read(e,p+(wide?8:4),w);*va=mulib_distro_elf_read(e,p+(wide?16:8),w);*size=mulib_distro_elf_read(e,p+(wide?32:16),w);
 return mulib_distro_range(*off,*size,e->n);
}
static inline int mulib_distro_elf_dynstr(const unsigned char *p,size_t n,uint64_t tag,size_t ordinal,mulib_distro_view *out){
 mulib_distro_elf e;if(!out||!mulib_distro_elf_open(p,n,&e))return 0;
 uint64_t dyn=0,bytes=0,addr=0,len=0,value=0;int found=0;
 for(size_t i=0;i<e.phnum;i++){uint64_t t,o,v,z;if(!mulib_distro_elf_ph(&e,i,&t,&o,&v,&z))return 0;if(t==2){dyn=o;bytes=z;break;}}
 size_t w=e.cls==2?8:4;if(!bytes||bytes%(w*2))return 0;
 for(uint64_t i=0;i<bytes;i+=w*2){const unsigned char *q=p+(size_t)(dyn+i);uint64_t t=mulib_distro_elf_read(&e,q,w),v=mulib_distro_elf_read(&e,q+w,w);if(!t)break;if(t==5)addr=v;if(t==10)len=v;if(t==tag&&!found){if(!ordinal){value=v;found=1;}else ordinal--;}}
 if(!found||value>=len)return 0;
 for(size_t i=0;i<e.phnum;i++){uint64_t t,o,v,z;if(!mulib_distro_elf_ph(&e,i,&t,&o,&v,&z))return 0;if(t==1&&addr>=v&&addr-v<=z&&len<=z-(addr-v)){const unsigned char *s=p+(size_t)(o+addr-v+value);const unsigned char *end=(const unsigned char*)memchr(s,0,(size_t)(len-value));if(!end)return 0;out->p=s;out->n=(size_t)(end-s);return 1;}}
 return 0;
}
#endif
