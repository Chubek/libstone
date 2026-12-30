/* MQTT fixed header and canonical variable-length remaining length codec.
 * Define MULIB_IMPL_MQTT in exactly one C translation unit.
 * See manual/mulib-mqtt.md for scope and ownership.
 */
#ifndef MULIB_MQTT_H
#define MULIB_MQTT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint8_t type,flags;uint32_t remaining;size_t header;} mulib_mqtt_fixed;
int mulib_mqtt_decode(const uint8_t *p,size_t n,mulib_mqtt_fixed *out);
int mulib_mqtt_length(uint32_t n,uint8_t out[4],size_t *used);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_MQTT) && !defined(MULIB_MQTT_IMPLEMENTED)
#define MULIB_MQTT_IMPLEMENTED
int mulib_mqtt_decode(const uint8_t *p,size_t n,mulib_mqtt_fixed *out){
    if(!p||!out||n<2)return 0;
    unsigned type=p[0]>>4,flags=p[0]&15;
    if(!type)return 0;
    if(type!=3){
        unsigned expect=(type==6||type==8||type==10)?2:0;
        if(flags!=expect)return 0;
    }
    else if((flags&6)==6||(!(flags&6)&&(flags&8)))return 0;
    uint32_t rem=0,m=1;
    for(size_t i=1;i<5&&i<n;i++){
        unsigned b=p[i];
        rem+=(b&127)*m;
        if(!(b&128)){
            if(i>1&&!(b&127))return 0;
            *out=(mulib_mqtt_fixed){
            (uint8_t)type,(uint8_t)flags,rem,i+1}
            ;
            return 1;
        }
        m*=128;
    }
    return 0;
}
int mulib_mqtt_length(uint32_t n,uint8_t out[4],size_t *used){
    if(!out||!used||n>268435455u)return 0;
    size_t k=0;
    do{
        uint8_t b=(uint8_t)(n%128);
        n/=128;
        if(n)b|=128;
        out[k++]=b;
    }
    while(n);
    *used=k;
    return 1;
}
#endif
