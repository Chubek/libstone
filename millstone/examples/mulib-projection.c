#define MULIB_IMPL_PROJECTION
#include "mulib-projection.h"
#include <assert.h>
int main(void) {
mulib_projection_state s={0,0};assert(mulib_projection_apply(&s,1,120));assert(!mulib_projection_apply(&s,1,120));assert(mulib_projection_apply(&s,2,-15)&&s.value==105);
return 0;
}
