#include "mulib-gnutar.h"
#include <assert.h>
int main(void) {
mulib_distro_view v;assert(mulib_gnutar('L',"long",5,&v)&&v.n==4);
return 0;
}
