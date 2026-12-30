#define MULIB_IMPL_I2C
#include "mulib-i2c.h"
#include <assert.h>
int main(void) {
uint8_t b=0;mulib_i2c_message m={0x50,0,0,&b,1};assert(mulib_i2c_valid(&m,1));m.address=0;assert(!mulib_i2c_valid(&m,1));
return 0;
}
