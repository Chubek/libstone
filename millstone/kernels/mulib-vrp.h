/* Greedy capacity-constrained route partition in supplied customer order.
 * Define MULIB_IMPL_VRP in exactly one C translation unit.
 * See manual/mulib-vrp.md for scope and ownership.
 */
#ifndef MULIB_VRP_H
#define MULIB_VRP_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_vrp_partition(const uint32_t *demand,size_t n,uint32_t capacity,size_t *vehicle,size_t *count);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VRP) && !defined(MULIB_VRP_IMPLEMENTED)
#define MULIB_VRP_IMPLEMENTED
int mulib_vrp_partition(const uint32_t *demand,size_t n,uint32_t capacity,size_t *vehicle,size_t *count){
    if(!demand||!vehicle||!count||!capacity)return 0;
    size_t routes=0;
    uint32_t used=0;
    for(size_t i=0;i<n;i++){
        if(!demand[i]||demand[i]>capacity)return 0;
        if(!routes||demand[i]>capacity-used){
            routes++;
            used=0;
        }
        used+=demand[i];
        vehicle[i]=routes-1;
    }
    *count=routes;
    return 1;
}
#endif
