/* Half-duplex transmit, turnaround and receive state machine.
 * Define MULIB_IMPL_RS485 in exactly one C translation unit.
 * See manual/mulib-rs485.md for scope and ownership.
 */
#ifndef MULIB_RS485_H
#define MULIB_RS485_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum {mulib_rs485_RX,mulib_rs485_TX,mulib_rs485_TURN} mulib_rs485_phase;
typedef struct {mulib_rs485_phase phase;uint64_t at;} mulib_rs485_state;
int mulib_rs485_start(mulib_rs485_state *s);
int mulib_rs485_drained(mulib_rs485_state *s,uint64_t now,uint64_t delay);
int mulib_rs485_poll(mulib_rs485_state *s,uint64_t now);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RS485) && !defined(MULIB_RS485_IMPLEMENTED)
#define MULIB_RS485_IMPLEMENTED
int mulib_rs485_start(mulib_rs485_state *s){
    if(!s||s->phase!=mulib_rs485_RX)return 0;
    s->phase=mulib_rs485_TX;
    return 1;
}
int mulib_rs485_drained(mulib_rs485_state *s,uint64_t now,uint64_t delay){
    if(!s||s->phase!=mulib_rs485_TX||delay>UINT64_MAX-now)return 0;
    s->phase=mulib_rs485_TURN;
    s->at=now+delay;
    return 1;
}
int mulib_rs485_poll(mulib_rs485_state *s,uint64_t now){
    if(!s||s->phase!=mulib_rs485_TURN||now<s->at)return 0;
    s->phase=mulib_rs485_RX;
    return 1;
}
#endif
