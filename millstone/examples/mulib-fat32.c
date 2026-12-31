#include "mulib-fat32.h"
#include <assert.h>
int main(void) {
unsigned char p[512]={0};uint64_t c;assert(!mulib_fat32(p,512,&c));
return 0;
}
