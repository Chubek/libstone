#define MULIB_IMPL_MQTT
#include "mulib-mqtt.h"
#include <assert.h>
int main(void) {
uint8_t p[]={0x30,0x80,1};mulib_mqtt_fixed f;assert(mulib_mqtt_decode(p,3,&f)&&f.remaining==128&&f.header==3);uint8_t b[4];size_t n;assert(mulib_mqtt_length(128,b,&n)&&n==2&&b[0]==128&&b[1]==1);
return 0;
}
