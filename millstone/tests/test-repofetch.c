#include "mulib-repofetch.h"
#include <assert.h>
int main(void) {
uint64_t a,b;assert(mulib_repofetch(100,90,20,&a,&b)&&a==90&&b==10);
return 0;
}
