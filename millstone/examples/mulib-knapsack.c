#define MULIB_IMPL_KNAPSACK
#include "mulib-knapsack.h"
#include <assert.h>
int main(void) {
uint32_t w[]={2,3},v[]={3,4},l[]={1,1};uint64_t d[7],o;assert(mulib_knapsack_solve(w,v,l,2,6,d,7,&o)&&o==7);assert(mulib_knapsack_solve(w,v,0,2,6,d,7,&o)&&o==9);
return 0;
}
