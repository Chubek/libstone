/* Build ESC/POS pulse command after validating pin, timing and host authorization.
 * Define MULIB_IMPL_CASHDRAWER in exactly one C translation unit.
 * See manual/mulib-cashdrawer.md for scope and ownership.
 */
#ifndef MULIB_CASHDRAWER_H
#define MULIB_CASHDRAWER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_cashdrawer_pulse(int authorized,uint8_t pin,uint8_t on,uint8_t off,uint8_t out[5]);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CASHDRAWER) && !defined(MULIB_CASHDRAWER_IMPLEMENTED)
#define MULIB_CASHDRAWER_IMPLEMENTED
int mulib_cashdrawer_pulse(int authorized,uint8_t pin,uint8_t on,uint8_t off,uint8_t out[5]){
    if(!authorized||!out||pin>1||!on||!off)return 0;
    out[0]=27;
    out[1]='p';
    out[2]=pin;
    out[3]=on;
    out[4]=off;
    return 1;
}
#endif
