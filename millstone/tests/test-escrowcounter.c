#define MULIB_IMPL_ESCROWCOUNTER
#include "mulib-escrowcounter.h"
#include <assert.h>
int main(void) {
mulib_escrowcounter_grant g[2];mulib_escrowcounter_state s={76,g,0,2};assert(mulib_escrowcounter_issue(&s,1,12)&&mulib_escrowcounter_issue(&s,2,8)&&s.free_rights==56);assert(mulib_escrowcounter_observe(&s,1,9)==1);assert(mulib_escrowcounter_observe(&s,1,13)==0);assert(mulib_escrowcounter_close(&s,1,9,1)==1&&mulib_escrowcounter_close(&s,2,7,1)==1&&s.free_rights==60);assert(mulib_escrowcounter_close(&s,1,9,1)==2);
return 0;
}
