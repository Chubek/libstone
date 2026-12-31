#include "mulib-fat16.h"
#include <assert.h>
int main(void) {
unsigned char p[512]={0};uint64_t c;assert(!mulib_fat16(p,512,&c));
return 0;
}
