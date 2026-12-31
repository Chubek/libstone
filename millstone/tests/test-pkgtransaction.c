#include "mulib-pkgtransaction.h"
#include <assert.h>
int main(void) {
unsigned s=0;assert(mulib_pkgtransaction(&s,0,1)&&s==1);assert(!mulib_pkgtransaction(&s,0,1));
return 0;
}
