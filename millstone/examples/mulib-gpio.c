#define MULIB_IMPL_GPIO
#include "mulib-gpio.h"
#include <assert.h>
int main(void) {
mulib_gpio_state s={0};int e;assert(mulib_gpio_sample(&s,0,0,5,&e));assert(mulib_gpio_sample(&s,1,1,5,&e)&&e==0);assert(mulib_gpio_sample(&s,6,1,5,&e)&&e==1);
return 0;
}
