#include "mulib-repoindex.h"
#include <assert.h>
int main(void) {
const char *n[]={"base"},*v[]={"1"};size_t k;assert(mulib_repoindex(n,v,1,"base","1",&k)&&k==0);
return 0;
}
