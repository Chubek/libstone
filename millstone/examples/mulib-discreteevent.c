#define MULIB_IMPL_DISCRETEEVENT
#include "mulib-discreteevent.h"
#include <assert.h>
int main(void) {
mulib_discreteevent_event h[3],o;size_t n=0;assert(mulib_discreteevent_push(h,&n,3,(mulib_discreteevent_event){2,1,0}));assert(mulib_discreteevent_push(h,&n,3,(mulib_discreteevent_event){1,2,0}));assert(mulib_discreteevent_push(h,&n,3,(mulib_discreteevent_event){1,1,0}));assert(mulib_discreteevent_pop(h,&n,&o)&&o.seq==1&&o.time==1);assert(mulib_discreteevent_pop(h,&n,&o)&&o.seq==2);
return 0;
}
