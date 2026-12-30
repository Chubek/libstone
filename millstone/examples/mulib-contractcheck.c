#define MULIB_IMPL_CONTRACTCHECK
#include "mulib-contractcheck.h"
#include <assert.h>
int main(void) {
mulib_contractcheck_predicate p[1]={0};size_t i;assert(!mulib_contractcheck_run(p,1,0,&i)&&i==0);
return 0;
}
