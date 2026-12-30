#define MULIB_IMPL_GS1_128
#include "mulib-gs1-128.h"
#include <assert.h>
int main(void) {
uint8_t w[12];size_t n;assert(mulib_gs1_128_numeric("0102",4,w,12,&n)&&n==6&&w[0]==105&&w[1]==102&&w[2]==1&&w[3]==2&&w[5]==106);
return 0;
}
