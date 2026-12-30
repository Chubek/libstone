#define MULIB_IMPL_TSP
#include "mulib-tsp.h"
#include <assert.h>
int main(void) {
uint32_t d[]={0,1,5,1,0,2,5,2,0};size_t o[3];uint8_t s[3];uint64_t c;assert(mulib_tsp_tour(d,3,0,o,s,&c)&&o[1]==1&&c==8);
return 0;
}
