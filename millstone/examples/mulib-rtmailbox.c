#define MULIB_IMPL_RTMAILBOX
#include "mulib-rtmailbox.h"
#include <assert.h>
int main(void) {
uint64_t b[2],v;mulib_rtmailbox_state s={b,2,0,0};assert(mulib_rtmailbox_push(&s,3)&&mulib_rtmailbox_push(&s,4)&&!mulib_rtmailbox_push(&s,5));assert(mulib_rtmailbox_pop(&s,&v)&&v==3);assert(mulib_rtmailbox_push(&s,5)&&mulib_rtmailbox_pop(&s,&v)&&v==4);
return 0;
}
