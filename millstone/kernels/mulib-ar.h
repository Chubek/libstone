
/** @file mulib-ar.h
 * @brief Ordinary Unix ar iteration and fixed header writing.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_AR_H
#define MULIB_AR_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-bincursor.h"
#include "mulib-binview.h"
#include "mulib-binspan.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_ar_next(mulib_bincursor *c,mulib_binview *member,char name[17]){if(!c||!c->p||!member||!name)return 0;size_t i=c->i;if(!i){if(c->n<8||memcmp(c->p,"!<arch>\n",8))return 0;i=8;}if(!mulib_binspan_range(c->n,i,60))return 0;const unsigned char *p=c->p+i;if(p[58]!=96||p[59]!=10)return 0;size_t z=0,k=48;while(k<58&&p[k]>=48&&p[k]<=57){unsigned d=p[k++]-48;if(z>(SIZE_MAX-d)/10)return 0;z=z*10+d;}if(k==48)return 0;while(k<58)if(p[k++]!=32)return 0;i+=60;if(z>c->n-i||(z&1)>c->n-i-z)return 0;memcpy(name,p,16);name[16]=0;k=16;while(k&&name[k-1]==32)name[--k]=0;member->p=c->p+i;member->n=z;c->i=i+z+(z&1);return 1;}
static inline int mulib_ar_header(unsigned char *p,size_t n,const char *name,size_t z){if(!p||n<60||!name||strlen(name)>16||z>UINT64_C(9999999999))return 0;char a[61];int k=snprintf(a,sizeof a,"%-16s%-12u%-6u%-6u%-8s%-10zu%c\n",name,0u,0u,0u,"100644",z,96);if(k!=60)return 0;memcpy(p,a,60);return 1;}
#ifdef __cplusplus
}
#endif
#endif
