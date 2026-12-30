#define MULIB_IMPL_SPI
#include "mulib-spi.h"
#include <assert.h>
int main(void) {
uint8_t b=0;mulib_spi_transfer t={1000000,0,8,2,&b,0};uint64_t ns;assert(mulib_spi_duration(&t,&ns)&&ns==16000);
return 0;
}
