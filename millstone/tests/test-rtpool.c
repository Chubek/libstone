#define MULIB_IMPL_RTPOOL
#include "mulib-rtpool.h"
#include <assert.h>
int main(void) {
size_t f[1],i;uint8_t u[1];mulib_rtpool_state s;assert(mulib_rtpool_init(&s,f,u,1)&&mulib_rtpool_take(&s,&i)&&i==0);assert(!mulib_rtpool_take(&s,&i));assert(mulib_rtpool_release(&s,0)&&!mulib_rtpool_release(&s,0));
return 0;
}
