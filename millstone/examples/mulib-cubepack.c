#define MULIB_IMPL_CUBEPACK
#include "mulib-cubepack.h"
#include <assert.h>
int main(void) {
mulib_cubepack_box a={0,0,0,2,2,2};assert(mulib_cubepack_fits(&a,1,(mulib_cubepack_box){2,0,0,2,2,2},4,4,4));assert(!mulib_cubepack_fits(&a,1,(mulib_cubepack_box){1,0,0,2,2,2},4,4,4));
return 0;
}
