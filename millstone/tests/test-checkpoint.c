#define MULIB_IMPL_CHECKPOINT
#include "mulib-checkpoint.h"
#include <assert.h>
int main(void) {
uint64_t v=3;assert(mulib_checkpoint_advance(&v,3,5)&&v==5);assert(!mulib_checkpoint_advance(&v,3,6));
return 0;
}
