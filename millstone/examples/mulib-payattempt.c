#define MULIB_IMPL_PAYATTEMPT
#include "mulib-payattempt.h"
#include <assert.h>
int main(void) {
mulib_payattempt_phase p=mulib_payattempt_PENDING;assert(mulib_payattempt_transition(&p,mulib_payattempt_UNKNOWN)==1);assert(!mulib_payattempt_transition(&p,mulib_payattempt_COMMITTED));assert(mulib_payattempt_transition(&p,mulib_payattempt_APPROVED)==1&&mulib_payattempt_transition(&p,mulib_payattempt_COMMITTED)==1);
return 0;
}
