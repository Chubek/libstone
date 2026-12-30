/* Sum tendered amounts and report outstanding balance or change.
 * Define MULIB_IMPL_TENDER in exactly one C translation unit.
 * See manual/mulib-tender.md for scope and ownership.
 */
#ifndef MULIB_TENDER_H
#define MULIB_TENDER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_tender_settle(uint64_t due,const uint64_t *parts,size_t n,uint64_t *remaining,uint64_t *change);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_TENDER) && !defined(MULIB_TENDER_IMPLEMENTED)
#define MULIB_TENDER_IMPLEMENTED
int mulib_tender_settle(uint64_t due,const uint64_t *parts,size_t n,uint64_t *remaining,uint64_t *change){
    if(!parts||!remaining||!change)return 0;
    uint64_t sum=0;
    for(size_t i=0;i<n;i++){
        if(parts[i]>UINT64_MAX-sum)return 0;
        sum+=parts[i];
    }
    *remaining=due>sum?due-sum:0;
    *change=sum>due?sum-due:0;
    return 1;
}
#endif
