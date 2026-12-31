#include "mulib-bootstrap-cycle.h"
#include <assert.h>
int main(void) {
mulib_distro_edge e[]={{0,1},{1,0}},x[2];uint8_t d[]={0,1};size_t o[2],s[2];assert(mulib_bootstrap_cycle(2,e,d,2,x,o,s));
return 0;
}
