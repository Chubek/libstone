#define MULIB_IMPL_SHELFLABEL
#include "mulib-shelflabel.h"
#include <assert.h>
int main(void) {
mulib_shelflabel_state s={0};assert(mulib_shelflabel_update(&s,1,999)&&mulib_shelflabel_ack(&s,1));assert(mulib_shelflabel_update(&s,2,800)&&!mulib_shelflabel_ack(&s,1));
return 0;
}
