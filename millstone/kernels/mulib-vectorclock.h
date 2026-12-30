/* Compare, merge and increment vector clocks with fixed member indices.
 * Define MULIB_IMPL_VECTORCLOCK in exactly one C translation unit.
 * See manual/mulib-vectorclock.md for scope and ownership.
 */
#ifndef MULIB_VECTORCLOCK_H
#define MULIB_VECTORCLOCK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum {mulib_vectorclock_EQUAL,mulib_vectorclock_BEFORE,mulib_vectorclock_AFTER,mulib_vectorclock_CONCURRENT} mulib_vectorclock_order;
mulib_vectorclock_order mulib_vectorclock_compare(const uint64_t *a,const uint64_t *b,size_t n);
void mulib_vectorclock_merge(uint64_t *a,const uint64_t *b,size_t n);
int mulib_vectorclock_tick(uint64_t *a,size_t n,size_t i);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VECTORCLOCK) && !defined(MULIB_VECTORCLOCK_IMPLEMENTED)
#define MULIB_VECTORCLOCK_IMPLEMENTED
mulib_vectorclock_order mulib_vectorclock_compare(const uint64_t *a,const uint64_t *b,size_t n){
    int l=0,g=0;
    for(size_t i=0;i<n;i++){
        l|=a[i]<b[i];
        g|=a[i]>b[i];
    }
    return l?(g?mulib_vectorclock_CONCURRENT:mulib_vectorclock_BEFORE):(g?mulib_vectorclock_AFTER:mulib_vectorclock_EQUAL);
}
void mulib_vectorclock_merge(uint64_t *a,const uint64_t *b,size_t n){
    for(size_t i=0;i<n;i++)if(b[i]>a[i])a[i]=b[i];
}
int mulib_vectorclock_tick(uint64_t *a,size_t n,size_t i){
    if(!a||i>=n||a[i]==UINT64_MAX)return 0;
    a[i]++;
    return 1;
}
#endif
