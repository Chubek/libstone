#define MULIB_IMPL_DIMENSION
#include "mulib-dimension.h"
#include <assert.h>
int main(void) {
mulib_dimension_value a={{1,0,0,0,0,0,0}},b={{0,0,1,0,0,0,0}},c;assert(mulib_dimension_combine(a,b,1,&c)&&c.e[0]==1&&c.e[2]==-1);
return 0;
}
