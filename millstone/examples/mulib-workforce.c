#define MULIB_IMPL_WORKFORCE
#include "mulib-workforce.h"
#include <assert.h>
int main(void) {
mulib_workforce_shift s[]={{0,2,2},{1,3,1}};uint32_t d[]={2,4,1};uint64_t c[3],g[3];assert(mulib_workforce_coverage(s,2,d,3,c,g)&&c[1]==3&&g[1]==1);
return 0;
}
