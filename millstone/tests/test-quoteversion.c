#define MULIB_IMPL_QUOTEVERSION
#include "mulib-quoteversion.h"
#include <assert.h>
int main(void) {
mulib_quoteversion_quote q={1,2,3,10};assert(mulib_quoteversion_valid(q,1,2,3,9));assert(!mulib_quoteversion_valid(q,1,2,3,10));
return 0;
}
