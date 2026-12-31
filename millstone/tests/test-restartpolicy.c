#include "mulib-restartpolicy.h"
#include <assert.h>
int main(void) {
uint64_t d;assert(mulib_restartpolicy(10,50,3,5,&d)&&d==50);assert(!mulib_restartpolicy(10,50,5,5,&d));
return 0;
}
