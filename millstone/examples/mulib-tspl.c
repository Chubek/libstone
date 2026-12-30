#define MULIB_IMPL_TSPL
#include "mulib-tspl.h"
#include <assert.h>
int main(void) {
char b[128];size_t n;assert(mulib_tspl_label("MILK",4,b,sizeof b,&n)&&strstr(b,"MILK")&&n==strlen(b));assert(!mulib_tspl_label("a\nb",3,b,sizeof b,&n));
return 0;
}
