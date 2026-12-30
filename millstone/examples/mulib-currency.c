#define MULIB_IMPL_CURRENCY
#include "mulib-currency.h"
#include <assert.h>
int main(void) {
mulib_currency_rate r={{'U','S','D'},{'E','U','R'},9,10},o;assert(mulib_currency_find(&r,1,"USD","EUR",&o)&&o.numerator==9);assert(!mulib_currency_find(&r,1,"usd","EUR",&o));
return 0;
}
