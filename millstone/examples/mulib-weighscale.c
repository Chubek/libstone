#define MULIB_IMPL_WEIGHSCALE
#include "mulib-weighscale.h"
#include <assert.h>
int main(void) {
mulib_weighscale_sample o;const char s[]="41,375,stable,g";assert(mulib_weighscale_parse(s,sizeof s-1,&o)&&o.seq==41&&o.grams==375&&o.stable);assert(!mulib_weighscale_parse("41,375,stable,kg",16,&o));
return 0;
}
