#define MULIB_IMPL_COMMITLOG
#include "mulib-commitlog.h"
#include <assert.h>
int main(void) {
mulib_commitlog_state s={0,mulib_commitlog_EMPTY};assert(mulib_commitlog_transition(&s,1,mulib_commitlog_PREPARED)==1);assert(mulib_commitlog_transition(&s,1,mulib_commitlog_COMMITTED)==1);assert(mulib_commitlog_transition(&s,1,mulib_commitlog_COMMITTED)==2);assert(!mulib_commitlog_transition(&s,1,mulib_commitlog_ABORTED));
return 0;
}
