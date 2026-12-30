#define MULIB_IMPL_ASSIGNMENT
#include "mulib-assignment.h"
#include <assert.h>
int main(void) {
uint32_t c[]={9,1,2,8};uint64_t dp[4],t;size_t p[4],a[2];assert(mulib_assignment_solve(c,2,dp,4,p,a,&t)&&t==3&&a[0]==1);

int64_t u[3],v[3],mv[3];size_t p2[3],way[3];uint8_t used[3];
assert(mulib_assignment_hungarian(c,2,u,v,mv,p2,way,used,a,&t)&&t==3&&a[0]==1);

return 0;
}
