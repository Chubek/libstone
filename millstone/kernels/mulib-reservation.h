/* Reserve and release bounded capacity.
 * Define MULIB_IMPL_RESERVATION in exactly one C translation unit.
 * See manual/mulib-reservation.md for scope and ownership.
 */
#ifndef MULIB_RESERVATION_H
#define MULIB_RESERVATION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t capacity,reserved;} mulib_reservation_state;
int mulib_reservation_take(mulib_reservation_state *s,uint64_t n);
int mulib_reservation_release(mulib_reservation_state *s,uint64_t n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RESERVATION) && !defined(MULIB_RESERVATION_IMPLEMENTED)
#define MULIB_RESERVATION_IMPLEMENTED
int mulib_reservation_take(mulib_reservation_state *s,uint64_t n) {
    if(!s||s->reserved>s->capacity||!n||n>s->capacity-s->reserved)return 0;
    s->reserved+=n;
    return 1;
}
int mulib_reservation_release(mulib_reservation_state *s,uint64_t n) {
    if(!s||s->reserved>s->capacity||!n||n>s->reserved)return 0;
    s->reserved-=n;
    return 1;
}
#endif
