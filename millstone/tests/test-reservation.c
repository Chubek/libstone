#define MULIB_IMPL_RESERVATION
#include "mulib-reservation.h"
#include <assert.h>
int main(void) {
mulib_reservation_state s={10,0};assert(mulib_reservation_take(&s,9));assert(!mulib_reservation_take(&s,2));assert(mulib_reservation_release(&s,3)&&s.reserved==6);
return 0;
}
