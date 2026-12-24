
/** @file mulib-jitsymbol.h
 * @brief Lookup caller-managed runtime symbol registrations.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_JITSYMBOL_H
#define MULIB_JITSYMBOL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{const char *name;uintptr_t address;} mulib_jitsymbol;
static inline int mulib_jitsymbol_find(const mulib_jitsymbol *a,size_t n,const char *name,uintptr_t *out){if(!a||!name||!out)return 0;for(size_t i=0;i<n;i++)if(a[i].name&&!strcmp(a[i].name,name)){*out=a[i].address;return 1;}return 0;}
#ifdef __cplusplus
}
#endif
#endif
