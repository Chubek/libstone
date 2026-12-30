/* Single-rate inclusive or exclusive tax split, floor in minor units.
 * Define MULIB_IMPL_TAXCALC in exactly one C translation unit.
 * See manual/mulib-taxcalc.md for scope and ownership.
 */
#ifndef MULIB_TAXCALC_H
#define MULIB_TAXCALC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_taxcalc_split(uint32_t amount,uint32_t bp,int inclusive,uint32_t *net,uint32_t *tax,uint32_t *gross);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_TAXCALC) && !defined(MULIB_TAXCALC_IMPLEMENTED)
#define MULIB_TAXCALC_IMPLEMENTED
int mulib_taxcalc_split(uint32_t amount,uint32_t bp,int inclusive,uint32_t *net,uint32_t *tax,uint32_t *gross) {
    if(!net||!tax||!gross||bp>10000)return 0;
    uint32_t t=(uint32_t)((uint64_t)amount*bp/(inclusive?10000+bp:10000));
    if(!inclusive&&amount>UINT32_MAX-t)return 0;
    *tax=t;
    *net=inclusive?amount-t:amount;
    *gross=inclusive?amount:amount+t;
    return 1;
}
#endif
