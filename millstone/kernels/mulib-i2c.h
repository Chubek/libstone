/* Validate address and ordered I²C read/write message descriptors.
 * Define MULIB_IMPL_I2C in exactly one C translation unit.
 * See manual/mulib-i2c.md for scope and ownership.
 */
#ifndef MULIB_I2C_H
#define MULIB_I2C_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint16_t address;uint8_t ten_bit,read;uint8_t *data;size_t length;} mulib_i2c_message;
int mulib_i2c_valid(const mulib_i2c_message *m,size_t n);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_I2C) && !defined(MULIB_I2C_IMPLEMENTED)
#define MULIB_I2C_IMPLEMENTED
int mulib_i2c_valid(const mulib_i2c_message *m,size_t n){
    if(!m||!n)return 0;
    for(size_t i=0;i<n;i++){
        if(m[i].ten_bit>1||m[i].read>1||!m[i].data||!m[i].length||m[i].address>(m[i].ten_bit?1023:127)||(!m[i].ten_bit&&(m[i].address<8||m[i].address>=120)))return 0;
    }
    return 1;
}
#endif
