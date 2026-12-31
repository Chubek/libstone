#include "mulib-cdcl.h"
#include <assert.h>
int main(void) {
int x[]={1,2},y[]={-1};mulib_cdcl_clause c[]={{x,2},{y,1}};int8_t m[2];assert(mulib_cdcl_solve(c,2,2,4,m)==1&&m[0]==-1&&m[1]==1);
return 0;
}
