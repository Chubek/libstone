#define MULIB_IMPL_STOCKAGING
#include "mulib-stockaging.h"
#include <assert.h>
int main(void) {
uint64_t a[]={0,5,10},u[]={5,10},o[3];uint32_t q[]={2,3,4};assert(mulib_stockaging_bucket(a,q,3,u,2,o)&&o[0]==2&&o[1]==3&&o[2]==4);
return 0;
}
