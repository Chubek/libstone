#define MULIB_IMPL_TENDER
#include "mulib-tender.h"
#include <assert.h>
int main(void) {
uint64_t p[]={30,80},r,c;assert(mulib_tender_settle(100,p,2,&r,&c)&&r==0&&c==10);
return 0;
}
