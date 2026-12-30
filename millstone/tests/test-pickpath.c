#define MULIB_IMPL_PICKPATH
#include "mulib-pickpath.h"
#include <assert.h>
int main(void) {
mulib_pickpath_point p[]={{0,0},{2,3},{4,3}};uint64_t v;assert(mulib_pickpath_length(p,3,&v)&&v==7);
return 0;
}
