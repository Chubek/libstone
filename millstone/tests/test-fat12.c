#include "mulib-fat12.h"
#include <assert.h>
int main(void) {
unsigned char p[512]={0};uint64_t c;assert(!mulib_fat12(p,512,&c));
return 0;
}
