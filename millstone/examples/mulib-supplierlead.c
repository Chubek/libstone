#define MULIB_IMPL_SUPPLIERLEAD
#include "mulib-supplierlead.h"
#include <assert.h>
int main(void) {
mulib_supplierlead_state s={0};double v;assert(mulib_supplierlead_add(&s,2)&&mulib_supplierlead_add(&s,4)&&s.mean==3);assert(mulib_supplierlead_variance(&s,&v)&&v==2);
return 0;
}
