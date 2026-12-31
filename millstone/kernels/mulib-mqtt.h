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

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_MQTT_EXT_H
#define MULIB_MQTT_EXT_H
#include "detail/mulib-intellimart-core.h"
/* MQTT 3.1.1 PUBLISH packet, restricted to printable ASCII topic names. */
typedef struct {const uint8_t *topic,*payload;size_t topic_length,payload_length;uint16_t packet_id;uint8_t flags;} mulib_mqtt_publish;
static inline int mulib_mqtt_publish_topic(const uint8_t *s,size_t n) {
    if(!s||!n||n>65535)return 0;
    for(size_t i=0;i<n;i++)if(s[i]<32||s[i]>126||s[i]=='+'||s[i]=='#')return 0;
    return 1;
}
static inline int mulib_mqtt_publish_decode(const uint8_t *p,size_t n,mulib_mqtt_publish *out,size_t *used) {
    mulib_mqtt_fixed h;
    if(!out||!used||!mulib_mqtt_decode(p,n,&h)||h.type!=3||h.remaining>n-h.header||h.remaining<2)return 0;
    const uint8_t *body=p+h.header;size_t z=(size_t)body[0]*256+body[1],q=(h.flags>>1)&3;
    if(z>h.remaining-2||!mulib_mqtt_publish_topic(body+2,z))return 0;
    size_t offset=2+z;uint16_t id=0;
    if(q){if(h.remaining-offset<2)return 0;id=(uint16_t)((uint16_t)body[offset]*256+body[offset+1]);if(!id)return 0;offset+=2;}
    out->topic=body+2;out->topic_length=z;out->packet_id=id;out->flags=h.flags;out->payload=body+offset;out->payload_length=h.remaining-offset;*used=h.header+h.remaining;return 1;
}
static inline int mulib_mqtt_publish_encode(mulib_mqtt_publish v,uint8_t *out,size_t cap,size_t *used) {
    unsigned q=(v.flags>>1)&3;size_t prefix=2+v.topic_length+(q?2:0);
    uint8_t length[4];size_t k;
    if(!out||!used||v.flags>15||q==3||(!q&&(v.flags&8))||(q?!v.packet_id:v.packet_id!=0)||!mulib_mqtt_publish_topic(v.topic,v.topic_length)||(!v.payload&&v.payload_length)||v.payload_length>268435455u-prefix||!mulib_mqtt_length((uint32_t)(prefix+v.payload_length),length,&k)||cap<k+1||prefix+v.payload_length>cap-k-1)return 0;
    out[0]=(uint8_t)(0x30|v.flags);memcpy(out+1,length,k);uint8_t *body=out+k+1;
    body[0]=(uint8_t)(v.topic_length>>8);body[1]=(uint8_t)v.topic_length;memcpy(body+2,v.topic,v.topic_length);
    if(q){body[2+v.topic_length]=(uint8_t)(v.packet_id>>8);body[3+v.topic_length]=(uint8_t)v.packet_id;}
    if(v.payload_length)memcpy(body+prefix,v.payload,v.payload_length);
    *used=1+k+prefix+v.payload_length;return 1;
}
#endif /* MULIB_MQTT_EXT_H */
