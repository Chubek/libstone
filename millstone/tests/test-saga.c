#define MULIB_IMPL_SAGA
#include "mulib-saga.h"
#include <assert.h>
int main(void) {
mulib_saga_state s={3,0,0};size_t i;int u;assert(mulib_saga_complete(&s,0,1));assert(mulib_saga_complete(&s,1,0));assert(mulib_saga_next(&s,&i,&u)&&i==0&&u);assert(mulib_saga_complete(&s,0,1));assert(!mulib_saga_next(&s,&i,&u));
return 0;
}
