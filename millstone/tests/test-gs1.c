#define MULIB_IMPL_GS1
#include "mulib-gs1.h"
#include <assert.h>
int main(void) {
const char s[]="(01)09506000134352(17)270630(10)LOT42";mulib_gs1_field f[3];size_t n;assert(mulib_gs1_parse(s,sizeof s-1,f,3,&n)&&n==3&&f[2].len==5);assert(!mulib_gs1_parse(s,sizeof s-1,f,2,&n));
return 0;
}
