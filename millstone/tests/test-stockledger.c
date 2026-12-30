#define MULIB_IMPL_STOCKLEDGER
#include "mulib-stockledger.h"
#include <assert.h>
int main(void) {
mulib_stockledger_move d[4];mulib_stockledger_ledger l={d,0,4};mulib_stockledger_move m={1,0,2,3,4,120};assert(mulib_stockledger_post(&l,m)==1);assert(mulib_stockledger_post(&l,m)==2);m.id=2;m.source=2;m.destination=5;m.quantity=15;assert(mulib_stockledger_post(&l,m)==1);int64_t v;assert(mulib_stockledger_balance(&l,2,3,4,&v)&&v==105);m.id=3;m.quantity=106;assert(!mulib_stockledger_post(&l,m));
return 0;
}
