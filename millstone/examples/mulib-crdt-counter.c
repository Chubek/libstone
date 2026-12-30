#define MULIB_IMPL_CRDT_COUNTER
#include "mulib-crdt-counter.h"
#include <assert.h>
int main(void) {
mulib_crdt_counter_component a[2]={{0,0},{0,0}},b[2]={{0,0},{3,0}};assert(mulib_crdt_counter_add(a,2,0,-1));mulib_crdt_counter_merge(a,b,2);int64_t v;assert(mulib_crdt_counter_value(a,2,&v)&&v==2);
return 0;
}
