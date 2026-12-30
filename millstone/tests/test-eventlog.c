#define MULIB_IMPL_EVENTLOG
#include "mulib-eventlog.h"
#include <assert.h>
int main(void) {
mulib_eventlog_log l={UINT64_MAX,0,0};uint64_t seq;uint8_t b=0;assert(!mulib_eventlog_write(&l,&b,1,&seq));
return 0;
}
