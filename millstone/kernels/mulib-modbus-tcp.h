/* Encode/decode Modbus MBAP header and PDU framing.
 * Define MULIB_IMPL_MODBUS_TCP in exactly one C translation unit.
 * See manual/mulib-modbus-tcp.md for scope and ownership.
 */
#ifndef MULIB_MODBUS_TCP_H
#define MULIB_MODBUS_TCP_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint16_t transaction;uint8_t unit;const uint8_t *pdu;size_t length;} mulib_modbus_tcp_frame;
int mulib_modbus_tcp_encode(mulib_modbus_tcp_frame f,uint8_t *out,size_t cap,size_t *used);
int mulib_modbus_tcp_decode(const uint8_t *p,size_t n,mulib_modbus_tcp_frame *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_MODBUS_TCP) && !defined(MULIB_MODBUS_TCP_IMPLEMENTED)
#define MULIB_MODBUS_TCP_IMPLEMENTED
int mulib_modbus_tcp_encode(mulib_modbus_tcp_frame f,uint8_t *out,size_t cap,size_t *used){
    if(!f.pdu||!out||!used||!f.length||f.length>253||cap<f.length+7)return 0;
    out[0]=(uint8_t)(f.transaction>>8);
    out[1]=(uint8_t)f.transaction;
    out[2]=out[3]=0;
    unsigned len=(unsigned)f.length+1;
    out[4]=(uint8_t)(len>>8);
    out[5]=(uint8_t)len;
    out[6]=f.unit;
    memcpy(out+7,f.pdu,f.length);
    *used=f.length+7;
    return 1;
}
int mulib_modbus_tcp_decode(const uint8_t *p,size_t n,mulib_modbus_tcp_frame *out){
    if(!p||!out||n<8||p[2]||p[3])return 0;
    size_t len=(size_t)p[4]*256+p[5];
    if(len<2||len>254||len!=n-6)return 0;
    *out=(mulib_modbus_tcp_frame){
    (uint16_t)((unsigned)p[0]*256+p[1]),p[6],p+7,len-1}
    ;
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_MODBUS_TCP_EXT_H
#define MULIB_MODBUS_TCP_EXT_H
#include "detail/mulib-intellimart-core.h"
/* Parse one MBAP frame from a TCP stream: 2 need more, 0 malformed. */
static inline int mulib_modbus_tcp_next(const uint8_t *p,size_t n,mulib_modbus_tcp_frame *out,size_t *used) {
    if(!p||!out||!used)return 0;
    if(n<6)return 2;
    size_t len=(size_t)p[4]*256+p[5];
    if(p[2]||p[3]||len<2||len>254)return 0;
    if(n<6+len)return 2;
    if(!mulib_modbus_tcp_decode(p,6+len,out))return 0;
    *used=6+len;return 1;
}
#endif /* MULIB_MODBUS_TCP_EXT_H */
