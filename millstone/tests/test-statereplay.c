#define MULIB_IMPL_STATEREPLAY
#include "mulib-statereplay.h"
#include <assert.h>
int main(void) {
mulib_statereplay_event e={1,2};uint64_t c=0;assert(!mulib_statereplay_replay(&e,1,&c,0,0)&&c==0);
return 0;
}
