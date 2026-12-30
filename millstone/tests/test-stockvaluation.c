#define MULIB_IMPL_STOCKVALUATION
#include "mulib-stockvaluation.h"
#include <assert.h>
int main(void) {
uint32_t v;assert(mulib_stockvaluation_average(10,100,10,200,&v)&&v==150);
return 0;
}
