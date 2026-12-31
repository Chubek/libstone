#include "mulib-buildsandbox.h"
#include <assert.h>
int main(void) {
uint64_t d;assert(mulib_buildsandbox(3,3,&d));assert(!mulib_buildsandbox(7,3,&d)&&d==4);
return 0;
}
