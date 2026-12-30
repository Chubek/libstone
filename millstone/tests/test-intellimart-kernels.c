/* Integration and regression checks for the Intellimart workbook. */
#define MULIB_IMPL_STOCKLEDGER
#define MULIB_IMPL_ESCROWCOUNTER
#define MULIB_IMPL_ROUNDING
#define MULIB_IMPL_DISCOUNT
#define MULIB_IMPL_RECEIPT
#define MULIB_IMPL_IDEMPOTENCY
#define MULIB_IMPL_OUTBOX
#define MULIB_IMPL_INBOX
#define MULIB_IMPL_GAPTRACKER
#define MULIB_IMPL_RECALL
#define MULIB_IMPL_EVENTLOG
#define MULIB_IMPL_STATEREPLAY
#define MULIB_IMPL_CONTRACTCHECK
#define MULIB_IMPL_DATAMATRIX
#define MULIB_IMPL_MONEY_ALLOCATE
#include "mulib-stockledger.h"
#include "mulib-escrowcounter.h"
#include "mulib-rounding.h"
#include "mulib-discount.h"
#include "mulib-receipt.h"
#include "mulib-idempotency.h"
#include "mulib-outbox.h"
#include "mulib-inbox.h"
#include "mulib-gaptracker.h"
#include "mulib-recall.h"
#include "mulib-eventlog.h"
#include "mulib-statereplay.h"
#include "mulib-contractcheck.h"
#include "mulib-datamatrix.h"
#include "mulib-money-allocate.h"
#include <assert.h>

static int append(void *ctx,uint64_t seq,const uint8_t *p,size_t n)
{
    uint64_t *stored=ctx;
    if(n!=1||*p==0||seq!=*stored+1)return 0;
    *stored=seq;
    return 1;
}
static int apply(void *ctx,const mulib_statereplay_event *e)
{
    uint64_t *total=ctx;
    if(e->payload>UINT64_MAX-*total)return 0;
    *total+=e->payload;
    return 1;
}
static int twenty(const void *p){return *(const uint64_t *)p==20;}

static void journal(void)
{
    mulib_stockledger_move moves[8],day[]={
        {1,0,1,10482,17,120},{2,1,2,10482,17,15},
        {3,1,3,10482,17,20},{4,1,4,10482,17,4},
        {5,1,2,10482,17,5}
    };
    mulib_stockledger_ledger ledger={moves,0,8};
    for(size_t i=0;i<5;i++)assert(mulib_stockledger_post(&ledger,day[i])==1);
    assert(mulib_stockledger_post(&ledger,day[4])==2);
    day[4].quantity++;
    assert(!mulib_stockledger_post(&ledger,day[4]));
    int64_t stock;
    assert(mulib_stockledger_balance(&ledger,1,10482,17,&stock)&&stock==76);
    mulib_escrowcounter_grant g[2];
    mulib_escrowcounter_state s={(uint64_t)stock,g,0,2};
    assert(mulib_escrowcounter_issue(&s,1,12));
    assert(mulib_escrowcounter_issue(&s,2,8));
    assert(mulib_escrowcounter_observe(&s,2,7)==1);
    assert(mulib_escrowcounter_observe(&s,1,9)==1);
    assert(mulib_escrowcounter_observe(&s,1,9)==2);
    assert(!mulib_escrowcounter_close(&s,1,9,0));
    assert(mulib_escrowcounter_close(&s,1,9,1)==1);
    assert(mulib_escrowcounter_close(&s,2,7,1)==1);
    assert(s.free_rights==60);
    assert(mulib_stockledger_post(&ledger,(mulib_stockledger_move){6,1,2,10482,17,9})==1);
    assert(mulib_stockledger_post(&ledger,(mulib_stockledger_move){7,1,2,10482,17,7})==1);
    assert(mulib_stockledger_balance(&ledger,1,10482,17,&stock)&&stock==60);
    assert(mulib_stockledger_post(&ledger,(mulib_stockledger_move){8,1,5,10482,17,60})==1);
    assert(mulib_stockledger_balance(&ledger,1,10482,17,&stock)&&stock==0);
    mulib_recall_custody c[]={{17,60,1},{17,20,0},{17,36,1},{17,4,1}};
    uint64_t a,b;assert(mulib_recall_totals(c,4,17,&a,&b)&&a==100&&b==20);
}
static void financial(void)
{
    uint32_t d,net;int64_t rounded;
    assert(mulib_rounding_div(999*20,100,mulib_rounding_FLOOR,&rounded));
    assert(mulib_discount_apply(999,2000,999,&d,&net)&&d==rounded&&net==800);
    mulib_receipt_line lines[]={{995,199,0},{999,d,0},{800,0,0}};
    mulib_receipt_totals totals;
    assert(mulib_receipt_sum(lines,3,&totals)&&totals.total==2396);
    /* Exhaustive small largest-remainder allocations and conservation. */
    for(uint32_t a=0;a<5;a++)for(uint32_t b=0;b<5;b++)for(uint32_t c=0;c<5;c++){
        uint32_t w[]={a,b,c},o[3];
        for(uint32_t total=0;total<25;total++){
            if(!a&&!b&&!c){assert(!mulib_money_allocate_split(total,w,3,o));continue;}
            assert(mulib_money_allocate_split(total,w,3,o));
            assert(o[0]+o[1]+o[2]==total);
            for(size_t j=0;j<3;j++){
                uint32_t floor=total*w[j]/(a+b+c);
                assert(o[j]==floor||o[j]==floor+1);
                if(!w[j])assert(!o[j]);
            }
        }
    }
}
static void delivery(void)
{
    uint64_t stored=0,seq;
    mulib_eventlog_log log={0,&stored,append};
    uint8_t payload=1;
    assert(mulib_eventlog_write(&log,&payload,1,&seq)&&seq==1&&stored==1);
    payload=0;assert(!mulib_eventlog_write(&log,&payload,1,&seq)&&log.last==1);
    mulib_outbox_record out[2];size_t n=0,index;
    assert(mulib_outbox_enqueue(out,&n,2,1,42)==1);
    assert(mulib_outbox_enqueue(out,&n,2,2,43)==1);
    mulib_inbox_key keys[2];size_t kn=0;
    mulib_gaptracker_state gap={0,0};
    assert(mulib_inbox_accept(keys,&kn,2,(mulib_inbox_key){1,1,2})==1);
    assert(mulib_gaptracker_observe(&gap,2)==1&&gap.contiguous==0);
    assert(mulib_inbox_accept(keys,&kn,2,(mulib_inbox_key){1,1,1})==1);
    assert(mulib_gaptracker_observe(&gap,1)==1&&gap.contiguous==2);
    assert(mulib_inbox_accept(keys,&kn,2,(mulib_inbox_key){1,1,1})==2);
    assert(mulib_outbox_ack(out,n,2));
    assert(mulib_outbox_next(out,n,&index)&&index==0);
    assert(mulib_outbox_ack(out,n,1)&&!mulib_outbox_next(out,n,&index));
    mulib_statereplay_event events[]={{1,8},{2,12}};
    uint64_t checkpoint=0,total=0;
    assert(mulib_statereplay_replay(events,2,&checkpoint,apply,&total)&&total==20);
    assert(mulib_statereplay_replay(events,2,&checkpoint,apply,&total)&&total==20);
    mulib_contractcheck_predicate checks[]={twenty};
    assert(mulib_contractcheck_run(checks,1,&total,&index)&&index==1);
}
static uint8_t gf_mul(uint8_t a,uint8_t b)
{
    uint8_t x=0;
    while(b){
        if(b&1)x^=a;
        b>>=1;unsigned t=(unsigned)a<<1;
        if(t&256)t^=0x12d;
        a=(uint8_t)t;
    }
    return x;
}
static void parity(void)
{
    uint8_t words[8],root=1;
    assert(mulib_datamatrix_codewords((const uint8_t *)"ABC",3,words));
    assert(words[0]==66&&words[1]==67&&words[2]==68);
    for(unsigned i=1;i<=5;i++){
        root=gf_mul(root,2);
        uint8_t s=0;
        for(unsigned j=0;j<8;j++)s=gf_mul(s,root)^words[j];
        assert(!s);
    }
}
int main(void){journal();financial();delivery();parity();return 0;}
