#include "mulib-maxsat.h"
#include <assert.h>
int main(void) {
int a[]={1},b[]={-1};const int *c[]={a,b};size_t l[]={1,1};uint32_t w[]={3,1};uint64_t m,s;assert(mulib_maxsat(c,l,w,2,1,2,&m,&s)==1&&m==1&&s==3);
return 0;
}
