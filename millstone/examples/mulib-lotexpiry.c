#define MULIB_IMPL_LOTEXPIRY
#include "mulib-lotexpiry.h"
#include <assert.h>
int main(void) {
int64_t d;assert(mulib_lotexpiry_days(100,99,&d)&&d==1);assert(!mulib_lotexpiry_days(INT64_MAX,-1,&d));
return 0;
}
