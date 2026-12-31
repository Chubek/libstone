/* Modbus RTU unit/PDU framing and CRC16 validation.
 * Define MULIB_IMPL_MODBUS_RTU in exactly one C translation unit.
 * See manual/mulib-modbus-rtu.md for scope and ownership.
 */
#ifndef MULIB_MODBUS_RTU_H
#define MULIB_MODBUS_RTU_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

uint16_t mulib_modbus_rtu_crc(const uint8_t *p,size_t n);
int mulib_modbus_rtu_encode(uint8_t unit,const uint8_t *p,size_t n,uint8_t *out,size_t cap,size_t *used);
int mulib_modbus_rtu_valid(const uint8_t *p,size_t n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_MODBUS_RTU) && !defined(MULIB_MODBUS_RTU_IMPLEMENTED)
#define MULIB_MODBUS_RTU_IMPLEMENTED
uint16_t mulib_modbus_rtu_crc(const uint8_t *p,size_t n){
    uint16_t c=0xffff;
    for(size_t i=0;i<n;i++){
        c^=p[i];
        for(int j=0;j<8;j++)c=(uint16_t)((c>>1)^((c&1)?0xa001:0));
    }
    return c;
}
int mulib_modbus_rtu_encode(uint8_t unit,const uint8_t *p,size_t n,uint8_t *out,size_t cap,size_t *used){
    if(!p||!out||!used||unit>247||!n||n>253||cap<n+3)return 0;
    out[0]=unit;
    memcpy(out+1,p,n);
    uint16_t c=mulib_modbus_rtu_crc(out,n+1);
    out[n+1]=(uint8_t)c;
    out[n+2]=(uint8_t)(c>>8);
    *used=n+3;
    return 1;
}
int mulib_modbus_rtu_valid(const uint8_t *p,size_t n){
    return p&&n>=4&&n<=256&&p[0]<=247&&mulib_modbus_rtu_crc(p,n)==0;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_MODBUS_RTU_EXT_H
#define MULIB_MODBUS_RTU_EXT_H
#include "detail/mulib-intellimart-core.h"
/* Shared PDU primitives for RTU/TCP holding/input register reads. */
static inline int mulib_modbus_rtu_read_request(uint8_t function,uint16_t address,uint16_t count,uint8_t out[5]) {
    if(!out||(function!=3&&function!=4)||!count||count>125||(uint32_t)address+count>65536)return 0;
    out[0]=function;out[1]=(uint8_t)(address>>8);out[2]=(uint8_t)address;out[3]=(uint8_t)(count>>8);out[4]=(uint8_t)count;return 1;
}
static inline int mulib_modbus_rtu_read_response(const uint8_t *p,size_t n,uint8_t function,uint16_t count,uint16_t *out) {
    if(!p||!out||(function!=3&&function!=4)||!count||count>125||n!=2+(size_t)count*2||p[0]!=function||p[1]!=count*2)return 0;
    for(size_t i=0;i<count;i++)out[i]=(uint16_t)((uint16_t)p[2+i*2]*256+p[3+i*2]);
    return 1;
}
#endif /* MULIB_MODBUS_RTU_EXT_H */
