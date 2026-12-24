
/** @file mulib-objgraph.h
 * @brief Directed dependency reachability.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_OBJGRAPH_H
#define MULIB_OBJGRAPH_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{size_t from,to;} mulib_objedge;
static inline int mulib_objgraph_reach(size_t n,const mulib_objedge *e,size_t ne,unsigned char *marked){if((n&&!marked)||(ne&&!e))return 0;for(size_t i=0;i<ne;i++)if(e[i].from>=n||e[i].to>=n)return 0;int changed;do{changed=0;for(size_t i=0;i<ne;i++)if(marked[e[i].from]&&!marked[e[i].to]){marked[e[i].to]=1;changed=1;}}while(changed);return 1;}
#ifdef __cplusplus
}
#endif
#endif
