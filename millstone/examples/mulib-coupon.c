#define MULIB_IMPL_COUPON
#include "mulib-coupon.h"
#include <assert.h>
int main(void) {
mulib_coupon_state s={10,20,1,0};assert(!mulib_coupon_redeem(&s,9));assert(mulib_coupon_redeem(&s,10));assert(!mulib_coupon_redeem(&s,11));
return 0;
}
