#define MULIB_IMPL_PROMOTION
#include "mulib-promotion.h"
#include <assert.h>
int main(void) {
mulib_promotion_rule r[]={{2,0,2000,1,1},{1,0,199,0,1}};uint32_t d;uint64_t id;assert(mulib_promotion_best(r,2,999,&d,&id)&&d==199&&id==1);
return 0;
}
