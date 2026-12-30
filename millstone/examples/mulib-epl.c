#define MULIB_IMPL_EPL
#include "mulib-epl.h"
#include <assert.h>
int main(void) {
char b[128];size_t n;assert(mulib_epl_label("MILK",4,b,sizeof b,&n)&&strstr(b,"MILK")&&n==strlen(b));assert(!mulib_epl_label("a\nb",3,b,sizeof b,&n));
return 0;
}
