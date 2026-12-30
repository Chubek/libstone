#define MULIB_IMPL_RULEMATCH
#include "mulib-rulematch.h"
#include <assert.h>
int main(void) {
mulib_rulematch_pred p={0,mulib_rulematch_LT,10};int64_t f[]={5};int m;assert(mulib_rulematch_eval(&p,1,f,1,&m)&&m);
return 0;
}
