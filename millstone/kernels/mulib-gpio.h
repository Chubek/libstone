/* Time-based binary input debounce with edge notification.
 * Define MULIB_IMPL_GPIO in exactly one C translation unit.
 * See manual/mulib-gpio.md for scope and ownership.
 */
#ifndef MULIB_GPIO_H
#define MULIB_GPIO_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t since,last;uint8_t stable,candidate,initialized;} mulib_gpio_state;
int mulib_gpio_sample(mulib_gpio_state *s,uint64_t now,int level,uint64_t debounce,int *edge);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_GPIO) && !defined(MULIB_GPIO_IMPLEMENTED)
#define MULIB_GPIO_IMPLEMENTED
int mulib_gpio_sample(mulib_gpio_state *s,uint64_t now,int level,uint64_t debounce,int *edge){
    if(!s||!edge||(level!=0&&level!=1)||(s->initialized&&(now<s->last||s->since>s->last||s->stable>1||s->candidate>1)))return 0;
    *edge=0;
    if(!s->initialized){
        *s=(mulib_gpio_state){
        now,now,(uint8_t)level,(uint8_t)level,1}
        ;
        return 1;
    }
    s->last=now;
    if(level!=s->candidate){
        s->candidate=(uint8_t)level;
        s->since=now;
    }
    if(s->stable!=s->candidate&&now-s->since>=debounce){
        s->stable=s->candidate;
        *edge=s->stable?1:-1;
    }
    return 1;
}
#endif
