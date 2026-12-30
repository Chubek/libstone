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
