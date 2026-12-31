/* Compile: cc -std=c11 -I millstone/kernels millstone/examples/intellimart-receiving.c -lm -o receiving */
#define MULIB_IMPL_STOCKLEDGER
#include "mulib-stockledger.h"
#include "mulib-goodsreceipt.h"
#include "mulib-replenishment.h"
#include <stdio.h>
int main(void) {
    mulib_purchaseorder_line line={101,12,0,0,199};
    mulib_purchaseorder order={1,&line,1,MULIB_PO_DRAFT};
    mulib_goodsreceipt_record records[1];
    mulib_goodsreceipt_item items[1],delivery={101,12};
    mulib_goodsreceipt_log receipts={records,0,1,items,0,1};
    mulib_stockledger_move moves[1],move={1,0,7,101,30,12};
    mulib_stockledger_ledger ledger={moves,0,1};
    /* In production, persist the two state changes in one host transaction. */
    if(!mulib_purchaseorder_open(&order)||
       !mulib_goodsreceipt_post(&receipts,&order,1,&delivery,1)||
       !mulib_stockledger_batch(&ledger,&move,1)||
       !mulib_purchaseorder_close(&order))return 1;
    int64_t on_hand;
    if(!mulib_stockledger_balance(&ledger,7,101,30,&on_hand)||on_hand<0)return 1;
    mulib_replenishment_input input={(uint64_t)on_hand,0,0,10,3,7,6,6,60};
    mulib_replenishment_result plan;
    if(!mulib_replenishment_plan(input,&plan))return 1;
    printf("replenish %llu units\n",(unsigned long long)plan.quantity);
    return 0;
}
