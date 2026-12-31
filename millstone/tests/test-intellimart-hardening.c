/* Regression and end-to-end tests for the Intellimart kernel audit. */
#include <assert.h>
#include <stdio.h>
#define MULIB_IMPL_ROUNDING
#include "mulib-rounding.h"
#define MULIB_IMPL_DECIMAL
#include "mulib-decimal.h"
#define MULIB_IMPL_MONEY_ALLOCATE
#include "mulib-money-allocate.h"
#define MULIB_IMPL_CURRENCY
#include "mulib-currency.h"
#define MULIB_IMPL_PERCENTAGE
#include "mulib-percentage.h"
#define MULIB_IMPL_QUANTITY
#include "mulib-quantity.h"
#define MULIB_IMPL_DIMENSION
#include "mulib-dimension.h"
#define MULIB_IMPL_UNITCONVERT
#include "mulib-unitconvert.h"
#define MULIB_IMPL_TAXCALC
#include "mulib-taxcalc.h"
#define MULIB_IMPL_DOUBLEENTRY
#include "mulib-doubleentry.h"
#define MULIB_IMPL_GTIN
#include "mulib-gtin.h"
#define MULIB_IMPL_SSCC
#include "mulib-sscc.h"
#define MULIB_IMPL_GLN
#include "mulib-gln.h"
#define MULIB_IMPL_GS1
#include "mulib-gs1.h"
#define MULIB_IMPL_GS1_DIGITAL_LINK
#include "mulib-gs1-digital-link.h"
#define MULIB_IMPL_GS1_128
#include "mulib-gs1-128.h"
#define MULIB_IMPL_EPC
#include "mulib-epc.h"
#define MULIB_IMPL_VARIABLE_BARCODE
#include "mulib-variable-barcode.h"
#define MULIB_IMPL_PRODUCT_CODE
#include "mulib-product-code.h"
#define MULIB_IMPL_DATAMATRIX
#include "mulib-datamatrix.h"
#define MULIB_IMPL_STOCKLEDGER
#include "mulib-stockledger.h"
#define MULIB_IMPL_STOCKBALANCE
#include "mulib-stockbalance.h"
#define MULIB_IMPL_RESERVATION
#include "mulib-reservation.h"
#define MULIB_IMPL_LOTALLOC
#include "mulib-lotalloc.h"
#define MULIB_IMPL_FEFO
#include "mulib-fefo.h"
#define MULIB_IMPL_STOCKCOUNT
#include "mulib-stockcount.h"
#define MULIB_IMPL_STOCKTRANSFER
#include "mulib-stocktransfer.h"
#define MULIB_IMPL_PACKAGING
#include "mulib-packaging.h"
#define MULIB_IMPL_PROVENANCE
#include "mulib-provenance.h"
#define MULIB_IMPL_RECALL
#include "mulib-recall.h"
#define MULIB_IMPL_BASKET
#include "mulib-basket.h"
#define MULIB_IMPL_PRICELIST
#include "mulib-pricelist.h"
#define MULIB_IMPL_PROMOTION
#include "mulib-promotion.h"
#define MULIB_IMPL_DISCOUNT
#include "mulib-discount.h"
#define MULIB_IMPL_COUPON
#include "mulib-coupon.h"
#define MULIB_IMPL_PRICEBREAK
#include "mulib-pricebreak.h"
#define MULIB_IMPL_BUNDLEPRICE
#include "mulib-bundleprice.h"
#define MULIB_IMPL_TENDER
#include "mulib-tender.h"
#define MULIB_IMPL_REFUND
#include "mulib-refund.h"
#define MULIB_IMPL_RECEIPT
#include "mulib-receipt.h"
#define MULIB_IMPL_EVENTLOG
#include "mulib-eventlog.h"
#define MULIB_IMPL_EVENTSTORE
#include "mulib-eventstore.h"
#define MULIB_IMPL_SNAPSHOT
#include "mulib-snapshot.h"
#define MULIB_IMPL_CHECKPOINT
#include "mulib-checkpoint.h"
#define MULIB_IMPL_COMMITLOG
#include "mulib-commitlog.h"
#define MULIB_IMPL_IDEMPOTENCY
#include "mulib-idempotency.h"
#define MULIB_IMPL_OUTBOX
#include "mulib-outbox.h"
#define MULIB_IMPL_INBOX
#include "mulib-inbox.h"
#define MULIB_IMPL_PROJECTION
#include "mulib-projection.h"
#define MULIB_IMPL_SAGA
#include "mulib-saga.h"
#define MULIB_IMPL_VECTORCLOCK
#include "mulib-vectorclock.h"
#define MULIB_IMPL_HYBRIDCLOCK
#include "mulib-hybridclock.h"
#define MULIB_IMPL_VERSIONVECTOR
#include "mulib-versionvector.h"
#define MULIB_IMPL_REPLICALOG
#include "mulib-replicalog.h"
#define MULIB_IMPL_GAPTRACKER
#include "mulib-gaptracker.h"
#define MULIB_IMPL_ESCROWCOUNTER
#include "mulib-escrowcounter.h"
#define MULIB_IMPL_CRDT_COUNTER
#include "mulib-crdt-counter.h"
#define MULIB_IMPL_CRDT_ORSET
#include "mulib-crdt-orset.h"
#define MULIB_IMPL_LEASE
#include "mulib-lease.h"
#define MULIB_IMPL_ANTIENTROPY
#include "mulib-antientropy.h"
#define MULIB_IMPL_MINCOSTFLOW
#include "mulib-mincostflow.h"
#define MULIB_IMPL_ASSIGNMENT
#include "mulib-assignment.h"
#define MULIB_IMPL_BINPACK
#include "mulib-binpack.h"
#define MULIB_IMPL_CUBEPACK
#include "mulib-cubepack.h"
#define MULIB_IMPL_KNAPSACK
#include "mulib-knapsack.h"
#define MULIB_IMPL_TSP
#include "mulib-tsp.h"
#define MULIB_IMPL_VRP
#include "mulib-vrp.h"
#define MULIB_IMPL_VRPTW
#include "mulib-vrptw.h"
#define MULIB_IMPL_FACILITYLOCATION
#include "mulib-facilitylocation.h"
#define MULIB_IMPL_WORKFORCE
#include "mulib-workforce.h"
#define MULIB_IMPL_SAFETYSTOCK
#include "mulib-safetystock.h"
#define MULIB_IMPL_REORDERPOINT
#include "mulib-reorderpoint.h"
#define MULIB_IMPL_EOQ
#include "mulib-eoq.h"
#define MULIB_IMPL_NEWSVENDOR
#include "mulib-newsvendor.h"
#define MULIB_IMPL_INTERMITTENT_DEMAND
#include "mulib-intermittent-demand.h"
#define MULIB_IMPL_DEMAND_SEASONALITY
#include "mulib-demand-seasonality.h"
#define MULIB_IMPL_SHELFLIFE
#include "mulib-shelflife.h"
#define MULIB_IMPL_RETAIL_MARKDOWN
#include "mulib-retail-markdown.h"
#define MULIB_IMPL_COLDCHAIN
#include "mulib-coldchain.h"
#define MULIB_IMPL_SHRINKAGE
#include "mulib-shrinkage.h"
#define MULIB_IMPL_RTSCHED
#include "mulib-rtsched.h"
#define MULIB_IMPL_EDF
#include "mulib-edf.h"
#define MULIB_IMPL_RATEMONO
#include "mulib-ratemono.h"
#define MULIB_IMPL_SCHEDULABILITY
#include "mulib-schedulability.h"
#define MULIB_IMPL_PRIORITYINHERIT
#include "mulib-priorityinherit.h"
#define MULIB_IMPL_PRIORITYCEILING
#include "mulib-priorityceiling.h"
#define MULIB_IMPL_RTMAILBOX
#include "mulib-rtmailbox.h"
#define MULIB_IMPL_RTPOOL
#include "mulib-rtpool.h"
#define MULIB_IMPL_WATCHDOG
#include "mulib-watchdog.h"
#define MULIB_IMPL_TIMINGWHEEL
#include "mulib-timingwheel.h"
#define MULIB_IMPL_MODBUS_RTU
#include "mulib-modbus-rtu.h"
#define MULIB_IMPL_MODBUS_TCP
#include "mulib-modbus-tcp.h"
#define MULIB_IMPL_RS485
#include "mulib-rs485.h"
#define MULIB_IMPL_CANBUS
#include "mulib-canbus.h"
#define MULIB_IMPL_CANOPEN
#include "mulib-canopen.h"
#define MULIB_IMPL_I2C
#include "mulib-i2c.h"
#define MULIB_IMPL_SPI
#include "mulib-spi.h"
#define MULIB_IMPL_GPIO
#include "mulib-gpio.h"
#define MULIB_IMPL_MQTT
#include "mulib-mqtt.h"
#define MULIB_IMPL_SERIALFRAME
#include "mulib-serialframe.h"
#define MULIB_IMPL_ESCPOS
#include "mulib-escpos.h"
#define MULIB_IMPL_ZPL
#include "mulib-zpl.h"
#define MULIB_IMPL_EPL
#include "mulib-epl.h"
#define MULIB_IMPL_TSPL
#include "mulib-tspl.h"
#define MULIB_IMPL_WEIGHSCALE
#include "mulib-weighscale.h"
#define MULIB_IMPL_WEIGHTFILTER
#include "mulib-weightfilter.h"
#define MULIB_IMPL_SCANNER
#include "mulib-scanner.h"
#define MULIB_IMPL_CASHDRAWER
#include "mulib-cashdrawer.h"
#define MULIB_IMPL_SHELFLABEL
#include "mulib-shelflabel.h"
#define MULIB_IMPL_DEVICESTATE
#include "mulib-devicestate.h"
#define MULIB_IMPL_DISCRETEEVENT
#include "mulib-discreteevent.h"
#define MULIB_IMPL_VIRTUALCLOCK
#include "mulib-virtualclock.h"
#define MULIB_IMPL_QUEUING
#include "mulib-queuing.h"
#define MULIB_IMPL_ARRIVALPROCESS
#include "mulib-arrivalprocess.h"
#define MULIB_IMPL_FAULTINJECT
#include "mulib-faultinject.h"
#define MULIB_IMPL_STATEREPLAY
#include "mulib-statereplay.h"
#define MULIB_IMPL_DECISIONTABLE
#include "mulib-decisiontable.h"
#define MULIB_IMPL_RULEMATCH
#include "mulib-rulematch.h"
#define MULIB_IMPL_WORKFLOW
#include "mulib-workflow.h"
#define MULIB_IMPL_CONTRACTCHECK
#include "mulib-contractcheck.h"
#define MULIB_IMPL_LOTEXPIRY
#include "mulib-lotexpiry.h"
#define MULIB_IMPL_STOCKVALUATION
#include "mulib-stockvaluation.h"
#define MULIB_IMPL_CASHROUND
#include "mulib-cashround.h"
#define MULIB_IMPL_SHIPMENTFILL
#include "mulib-shipmentfill.h"
#define MULIB_IMPL_SUPPLIERLEAD
#include "mulib-supplierlead.h"
#define MULIB_IMPL_CYCLECOUNT
#include "mulib-cyclecount.h"
#define MULIB_IMPL_STOCKAGING
#include "mulib-stockaging.h"
#define MULIB_IMPL_PICKPATH
#include "mulib-pickpath.h"
#define MULIB_IMPL_PAYATTEMPT
#include "mulib-payattempt.h"
#define MULIB_IMPL_QUOTEVERSION
#include "mulib-quoteversion.h"
#include "mulib-purchaseorder.h"
#include "mulib-goodsreceipt.h"
#include "mulib-stockhold.h"
#include "mulib-inventory-reconcile.h"
#include "mulib-replenishment.h"
#include "mulib-supplier-score.h"
#include "mulib-planogram.h"
#include "mulib-slotting.h"
#include "mulib-orderbatch.h"
#include "mulib-dockbooking.h"
#include "mulib-priceaudit.h"
#include "mulib-retail-taxallocation.h"
#include "mulib-cashreconcile.h"
#include "mulib-loyaltyledger.h"
#include "mulib-returnauthorization.h"
#include "mulib-retail-wal.h"
#include "mulib-device-command.h"
#include "mulib-device-backoff.h"
#include "mulib-iot-telemetry.h"
#include "mulib-synth-artifact.h"

static int saved(void *ctx,const uint8_t *p,size_t n) {
    size_t *written=ctx; assert(p&&n>=24);*written=n;return 1;
}
static int applied(void *ctx,const mulib_retail_wal_record *r) {
    uint64_t *sum=ctx;*sum+=r->payload[0];return 1;
}
static int replayed(void *ctx,const mulib_statereplay_event *e) {
    uint64_t *sum=ctx;*sum+=e->payload;return 1;
}
static int event_append(void *ctx,uint64_t stream,uint64_t expected,const uint64_t *events,size_t n) {
    uint64_t *sum=ctx;assert(stream==1&&expected==0&&n==2);*sum=events[0]+events[1];return 1;
}
/* Fake verification only tests wiring, never production crypto. */
static int test_digest(void *ctx,const uint8_t *p,size_t n,uint8_t out[32]) {
    (void)ctx;memset(out,0,32);for(size_t i=0;i<n;i++)out[i%32]^=p[i];return 1;
}
static int test_signature(void *ctx,const uint8_t *p,size_t n,const uint8_t *sig,size_t sn) {
    (void)ctx;return n==88&&!memcmp(p,"IMA1",4)&&sn==1&&sig[0]==42;
}
static void retail(void) {
    mulib_purchaseorder_line lines[]={{1,10,0,0,100},{2,5,0,0,250}};
    mulib_purchaseorder po={42,lines,2,MULIB_PO_DRAFT};uint64_t total;
    assert(mulib_purchaseorder_total(&po,&total)&&total==2250);
    assert(mulib_purchaseorder_open(&po)&&!mulib_purchaseorder_close(&po));
    mulib_goodsreceipt_record records[3];mulib_goodsreceipt_item history[5];
    mulib_goodsreceipt_log receipts={records,0,3,history,0,5};
    mulib_goodsreceipt_item items[]={{1,7},{2,6}};
    assert(!mulib_goodsreceipt_post(&receipts,&po,1,items,2)&&lines[0].received==0&&receipts.count==0);
    items[1].quantity=5;
    assert(mulib_goodsreceipt_post(&receipts,&po,1,items,2)==1&&lines[0].received==7&&lines[1].received==5);
    assert(mulib_goodsreceipt_post(&receipts,&po,1,items,2)==2);
    items[0].quantity=8;assert(!mulib_goodsreceipt_post(&receipts,&po,1,items,2));
    assert(mulib_purchaseorder_apply(&po,1,3,1)&&mulib_purchaseorder_close(&po));
    assert(mulib_purchaseorder_total(&po,&total)&&total==1950);
    mulib_stockhold_entry slots[4];mulib_stockhold_book holds={slots,0,4};
    assert(mulib_stockhold_reserve(&holds,1,1,1,6,100,0,10)==1);
    assert(mulib_stockhold_reserve(&holds,1,1,1,6,100,0,10)==2);
    assert(!mulib_stockhold_reserve(&holds,2,1,1,5,100,0,10));
    assert(mulib_stockhold_consume(&holds,1,1,2)&&mulib_stockhold_reserved(&holds,1,1,1,&total)&&total==4);
    assert(mulib_stockhold_release(&holds,1)==1&&mulib_stockhold_release(&holds,1)==2);
    assert(mulib_stockhold_reserve(&holds,2,1,1,10,5,1,10)==1&&!mulib_stockhold_consume(&holds,2,5,1));
    mulib_inventory_reconcile_item a[]={{1,1,1,10},{2,1,1,5}}, b[]={{1,1,1,7},{3,1,1,9}};
    mulib_inventory_reconcile_change changes[3];size_t used=0;
    assert(!mulib_inventory_reconcile_compare(a,2,b,2,changes,2,&used)&&used==0);
    assert(mulib_inventory_reconcile_compare(a,2,b,2,changes,3,&used)&&used==3&&changes[0].delta==-3&&changes[1].delta==-5&&changes[2].delta==9);
    mulib_replenishment_input ri={10,0,4,12,3,10,8,6,18};mulib_replenishment_result rr;
    assert(mulib_replenishment_plan(ri,&rr)&&rr.quantity==18&&rr.shortfall==1&&rr.target==25);
    mulib_supplier_score_candidate sc[]={{2,{100,100,100,100,100},1},{1,{100,100,100,100,100},1},{3,{10000,10000,10000,10000,10000},0}};
    uint16_t w[]={1,1,1,1,1};size_t best;
    assert(mulib_supplier_score_choose(sc,3,w,&best,&total)&&best==1&&total==500);
    mulib_planogram_shelf shelf={1,100,40,30,50};
    mulib_planogram_placement pl[]={{1,1,0,10,20,20,4,5},{2,1,40,10,20,20,4,5}};
    assert(mulib_planogram_validate(&shelf,1,pl,2));pl[1].x=39;assert(!mulib_planogram_validate(&shelf,1,pl,2));
    mulib_slotting_item sk[]={{1,10,5,1,1,1},{2,20,4,1,1,1}};
    mulib_slotting_slot sl[]={{1,2,5,2,2,2},{2,1,5,2,2,2}};size_t assignment[2],rank[2];uint8_t flags[2];
    assert(mulib_slotting_plan(sk,2,sl,2,assignment,flags,rank)&&assignment[1]==1&&assignment[0]==0);
    mulib_orderbatch_order orders[]={{1,3,2,1},{2,4,4,1},{3,2,2,1}};
    mulib_orderbatch_capacity rem[2],limit={5,5,2};size_t batches,assign3[3];
    assert(mulib_orderbatch_plan(orders,3,limit,rem,2,assign3,&batches)&&batches==2&&assign3[2]==0);
    mulib_dockbooking_entry docks[3];mulib_dockbooking_book db={docks,0,3};
    assert(mulib_dockbooking_reserve(&db,1,1,10,20)==1);
    assert(!mulib_dockbooking_reserve(&db,2,1,19,21)&&mulib_dockbooking_reserve(&db,2,1,20,30)==1);
    assert(mulib_dockbooking_earliest(&db,1,5,6,40,&total)&&total==30);
    assert(mulib_dockbooking_cancel(&db,1)==1&&mulib_dockbooking_earliest(&db,1,5,6,40,&total)&&total==5);
    mulib_priceaudit_price expected[]={{1,2,10},{2,1,20}},actual[]={{1,1,12},{3,1,50}};
    mulib_priceaudit_issue issues[3];
    assert(mulib_priceaudit_compare(expected,2,actual,2,issues,3,&used)&&used==3&&issues[0].status==MULIB_PRICEAUDIT_STALE&&issues[0].delta==2&&issues[1].status==MULIB_PRICEAUDIT_UNKNOWN&&issues[2].status==MULIB_PRICEAUDIT_MISSING);
    mulib_retail_taxallocation_line tl[]={{2,1},{1,1},{3,1}};mulib_retail_taxallocation_share shares[3];
    assert(mulib_retail_taxallocation_allocate(tl,3,5000,shares,&total)&&total==2&&shares[0].tax==1&&shares[1].tax==1&&shares[2].tax==0);
    mulib_cashreconcile_denom money[]={{10,5},{5,2}};mulib_cashreconcile_flow cf={20,50,0,5,0};mulib_cashreconcile_result cash;
    assert(mulib_cashreconcile_close(cf,money,2,&cash)&&cash.expected==65&&cash.counted==60&&cash.variance==-5);
    mulib_loyaltyledger_entry points[4],credit={1,1,10,0,0},debit={2,1,4,0,1},rev={3,1,4,2,0};
    mulib_loyaltyledger ll={points,0,4};
    assert(mulib_loyaltyledger_post(&ll,credit)==1&&mulib_loyaltyledger_post(&ll,credit)==2&&mulib_loyaltyledger_post(&ll,debit)==1&&mulib_loyaltyledger_post(&ll,rev)==1);
    rev.id=4;assert(!mulib_loyaltyledger_post(&ll,rev)&&mulib_loyaltyledger_balance(&ll,1,&total)&&total==10);
    mulib_returnauthorization_entry ret[3];mulib_returnauthorization_book rb={ret,0,3};mulib_returnauthorization_sale sale={1,2,5,500};
    assert(mulib_returnauthorization_post(&rb,sale,1,3,300)==1&&mulib_returnauthorization_post(&rb,sale,1,3,300)==2);
    assert(!mulib_returnauthorization_post(&rb,sale,2,3,100)&&!mulib_returnauthorization_post(&rb,sale,2,2,201)&&mulib_returnauthorization_post(&rb,sale,2,2,200)==1);
}
static void runtime(void) {
    uint8_t wire[256],bytes[]={7,8,9};size_t n=0,consumed=0,saved_bytes=0;uint64_t seq=0,sum=0;
    mulib_retail_wal_record rec={1,1,bytes,3},decoded;
    assert(mulib_retail_wal_append(&seq,rec,wire,sizeof wire,saved,&saved_bytes)&&seq==1&&saved_bytes==27);
    assert(mulib_retail_wal_decode(wire,saved_bytes-1,&decoded,&n)==2);
    seq=0;assert(mulib_retail_wal_replay(wire,saved_bytes,&seq,&consumed,applied,&sum)==1&&seq==1&&sum==7&&consumed==saved_bytes);
    wire[20]^=1;assert(!mulib_retail_wal_decode(wire,saved_bytes,&decoded,&n));
    mulib_device_command command={0};
    assert(mulib_device_command_start(&command,1,1,3,10,5,2));
    assert(!mulib_device_command_ack(&command,2,1,11)&&!mulib_device_command_retry(&command,14,5));
    assert(mulib_device_command_retry(&command,15,5)==1&&mulib_device_command_retry(&command,20,5)==2);
    assert(mulib_device_command_start(&command,2,1,3,21,5,2)&&mulib_device_command_ack(&command,2,1,22)==1&&mulib_device_command_ack(&command,2,1,23)==2);
    mulib_device_backoff bo={10,25,0};uint64_t delay;
    assert(mulib_device_backoff_next(&bo,20,&delay)&&delay==9);
    assert(mulib_device_backoff_next(&bo,20,&delay)&&delay==20);
    assert(mulib_device_backoff_next(&bo,25,&delay)&&delay==25);mulib_device_backoff_reset(&bo);assert(bo.attempt==0);
    mulib_iot_telemetry_state st={0};mulib_iot_telemetry_policy pol={0,6,10};double variance;
    assert(mulib_iot_telemetry_add(&st,pol,1,8)&&mulib_iot_telemetry_add(&st,pol,6,4)&&mulib_iot_telemetry_add(&st,pol,20,8));
    assert(st.excursion_time==5&&st.missing_time==14&&st.excursions==2&&mulib_iot_telemetry_variance(&st,&variance)&&variance>5);
    assert(!mulib_iot_telemetry_add(&st,pol,20,3));
    mulib_synth_artifact_manifest manifest={0};mulib_synth_artifact_policy policy={0};uint8_t sig=42;
    manifest.abi=policy.abi=1;manifest.capabilities=1;policy.allowed_capabilities=1;manifest.artifact_size=3;policy.max_size=10;
    test_digest(NULL,bytes,3,manifest.artifact_digest);
    assert(mulib_synth_artifact_authorize(&manifest,&policy,bytes,3,&sig,1,test_digest,test_signature,NULL));
    manifest.capabilities=2;assert(!mulib_synth_artifact_authorize(&manifest,&policy,bytes,3,&sig,1,test_digest,test_signature,NULL));
}
static void existing(void) {
    int64_t delta;uint32_t val;uint64_t amount;size_t used;
    assert(mulib_stockcount_delta(UINT64_C(1)<<63,0,&delta)&&delta==INT64_MIN);
    assert(mulib_stockvaluation_average(UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX,&val)&&val==UINT32_MAX);
    mulib_lotalloc_lot lots[]={{1,3},{1,3}};uint64_t allocation[2]={99,99};
    assert(!mulib_lotalloc_plan(lots,2,4,allocation)&&allocation[0]==99);
    mulib_fefo_lot fefo[]={{1,3,30},{2,4,20}};
    assert(mulib_fefo_allocate(fefo,2,0,5,allocation)&&allocation[0]==1&&allocation[1]==4);
    mulib_stockledger_move log[4],moves[]={{1,0,1,1,1,10},{2,1,2,1,1,11}};
    mulib_stockledger_ledger ledger={log,0,4};
    assert(!mulib_stockledger_batch(&ledger,moves,2)&&ledger.count==0);
    moves[1].quantity=3;assert(mulib_stockledger_batch(&ledger,moves,2)&&ledger.count==2);
    mulib_decimal_value a={123,2},b={2,0},c;
    assert(mulib_decimal_add_aligned(a,b,&c)&&c.coefficient==323&&c.scale==2&&!mulib_decimal_rescale(a,1,&c));
    mulib_currency_rate rate;assert(mulib_currency_find(NULL,0,"EUR","EUR",&rate)&&mulib_currency_convert(UINT64_MAX,rate,&amount)&&amount==UINT64_MAX);
    mulib_pricelist_price prices[]={{1,1,0,10,100},{1,1,0,10,101}},price;
    assert(!mulib_pricelist_lookup(prices,2,1,2,&price));
    mulib_pricebreak_tier tiers[]={{1,3},{1,4}};assert(!mulib_pricebreak_total(tiers,2,10,&amount));
    char scan[20];assert(mulib_scanner_gs1("]C101\03510\r\n",10,scan,sizeof scan,&used)&&used==5&&scan[2]==29);
    mulib_projection_state state={0,INT64_MAX-1};int64_t changes[]={1,1};
    assert(!mulib_projection_batch(&state,1,changes,2)&&state.seq==0);
    mulib_supplierlead_state sa={0},sb={0};assert(mulib_supplierlead_add(&sa,2)&&mulib_supplierlead_add(&sb,4)&&mulib_supplierlead_merge(&sa,&sb)&&sa.mean==3&&sa.m2==2);
    mulib_gaptracker_state gap={UINT64_MAX-1,2};assert(!mulib_gaptracker_observe(&gap,UINT64_MAX));
    mulib_crdt_counter_component counter={0,UINT64_C(1)<<63};assert(mulib_crdt_counter_value(&counter,1,&delta)&&delta==INT64_MIN);
    mulib_lease_state lease={0};assert(mulib_lease_acquire(&lease,1,1,4)&&mulib_lease_renew(&lease,1,1,2,5)&&mulib_lease_release(&lease,1,1,3)&&!mulib_lease_valid(&lease,1,1,3));

    mulib_ratemono_task rm[]={{1,0,1,1},{2,5,1,1}};assert(mulib_ratemono_choose(rm,2,&used)&&used==1);
    mulib_gpio_state gpio={9,5,0,0,1};int edge;assert(!mulib_gpio_sample(&gpio,6,1,1,&edge));
    mulib_watchdog_state wd={0,0,1};assert(!mulib_watchdog_expired(&wd,1));
    mulib_rtpool_state pool={NULL,NULL,1,1};assert(!mulib_rtpool_take(&pool,&used));
    mulib_statereplay_event events[]={{1,4},{3,5}};uint64_t checkpoint=0,sum=0;
    assert(!mulib_statereplay_ordered(events,2,&checkpoint,replayed,&sum)&&checkpoint==0&&sum==0);
    events[1].seq=2;assert(mulib_statereplay_ordered(events,2,&checkpoint,replayed,&sum)&&sum==9);
    mulib_eventstore_version ver={1,0};uint64_t ev[]={4,5};assert(mulib_eventstore_append(&ver,0,ev,2,event_append,&sum)&&ver.revision==2&&sum==9);
    uint8_t wire[64],data[]={1,2,3};mulib_snapshot_header sh;const uint8_t *payload;
    assert(mulib_snapshot_encode(3,data,3,wire,sizeof wire,&used)&&mulib_snapshot_decode(wire,used,&sh,&payload)&&sh.revision==3&&payload[2]==3);
    wire[4]^=1;assert(!mulib_snapshot_decode(wire,used,&sh,&payload));
    mulib_mincostflow_edge graph[]={{0,1,1,2,1},{1,0,0,0,-1},{0,1,3,3,2},{1,0,2,0,-2}},scratch[4];int64_t dist[2];size_t prev[2];uint32_t sent;
    assert(mulib_mincostflow_solve(graph,4,2,0,1,4,scratch,dist,prev,&sent,&delta)&&sent==4&&delta==6);
    uint32_t items[]={2,2,6,6},remaining[2];size_t order[4],assignment[4],bins;
    assert(mulib_binpack_decreasing(items,4,8,remaining,2,&bins,assignment,order)&&bins==2);
    uint32_t matrix[]={0,1,9,1,1,0,1,9,9,1,0,1,1,9,1,0};size_t tour[]={0,2,1,3};
    assert(mulib_tsp_twoopt(matrix,4,tour,5,&amount)&&amount==4);
    mulib_pickpath_point p[]={{5,0},{1,0}},start={0,0};uint8_t seen[2];assert(mulib_pickpath_nearest(p,2,start,order,seen,&amount)&&order[0]==1&&amount==5);
    mulib_queuing_result queue;assert(mulib_queuing_mmc(1,1,2,&queue)&&fabs(queue.queue-1.0/3)<1e-10);
    uint8_t req[5],response[]={3,4,0,1,0,2};uint16_t regs[2];
    assert(mulib_modbus_rtu_read_request(3,10,2,req)&&mulib_modbus_rtu_read_response(response,sizeof response,3,2,regs)&&regs[1]==2);
    mulib_modbus_tcp_frame frame={1,1,req,5},got;assert(mulib_modbus_tcp_encode(frame,wire,sizeof wire,&used));size_t consumed;
    assert(mulib_modbus_tcp_next(wire,used-1,&got,&consumed)==2&&mulib_modbus_tcp_next(wire,used,&got,&consumed)==1&&consumed==used);
    unsigned dlc;assert(mulib_canbus_length_dlc(64,1,&dlc)&&dlc==15&&!mulib_canbus_length_dlc(9,1,&dlc));
    mulib_canbus_frame can={0};assert(!mulib_canbus_matches(&can,0,UINT32_MAX,0));
    assert(mulib_canopen_upload(0x1234,3,wire)&&wire[0]==0x40&&wire[1]==0x34);
    wire[0]=0x80;wire[4]=1;assert(mulib_canopen_abort(wire,0x1234,3,&val)&&val==1);
    const uint8_t topic[]="store/a";mulib_mqtt_publish pub={topic,data,7,3,7,2},decoded;
    assert(mulib_mqtt_publish_encode(pub,wire,sizeof wire,&used)&&mulib_mqtt_publish_decode(wire,used,&decoded,&consumed)&&decoded.packet_id==7&&decoded.payload_length==3&&decoded.payload[2]==3);
    assert(!mulib_mqtt_publish_decode(wire,used-1,&decoded,&consumed));
    char digit;assert(mulib_gtin_check_digit("400638133393",12,&digit)&&digit=='1');
    assert(mulib_sscc_check_digit("00000000000000000",17,&digit)&&digit=='0');
    assert(mulib_gln_check_digit("400638133393",12,&digit)&&digit=='1');
    const char raw[]="01040063813339311724022910LOT\03521ABC";mulib_gs1_field fields[4];
    assert(mulib_gs1_parse_raw(raw,sizeof raw-1,2000,fields,4,&used)&&used==4&&fields[2].len==3);
    const char bad[]="17230229";assert(!mulib_gs1_parse_raw(bad,sizeof bad-1,2000,fields,4,&used));
    assert(mulib_gs1_128_numeric("012345",6,wire,sizeof wire,&used)&&mulib_gs1_128_decode_numeric(wire,used,scan,sizeof scan,&consumed)&&!strcmp(scan,"012345"));
    for(unsigned i=0;i<7;i++){
        mulib_epc_sgtin96 tag={3,(uint8_t)i,123456,7,UINT64_C(123456789)},back;
        assert(mulib_epc_sgtin96_encode(tag,wire)&&mulib_epc_sgtin96_decode(wire,&back)&&back.filter==tag.filter&&back.partition==tag.partition&&back.company==tag.company&&back.item==tag.item&&back.serial==tag.serial);
    }
    mulib_provenance_edge pedges[]={{0,1},{1,2}};size_t topology[3],degrees[3];
    assert(mulib_provenance_toposort(pedges,2,3,topology,degrees)&&topology[2]==2);
    pedges[1].child=0;assert(!mulib_provenance_toposort(pedges,2,3,topology,degrees));
    mulib_stocktransfer_state transfer={10,0,0};mulib_stocktransfer_update transferlog[2],update={1,5,0};size_t updates=0;
    assert(mulib_stocktransfer_once(&transfer,transferlog,&updates,2,update)==1&&mulib_stocktransfer_once(&transfer,transferlog,&updates,2,update)==2&&transfer.received==5);
    size_t waits[]={1,2,SIZE_MAX};assert(mulib_priorityinherit_deadlock(waits,3)==1);waits[2]=0;assert(mulib_priorityinherit_deadlock(waits,3)==2);
    mulib_timingwheel_timer timers[4];mulib_timingwheel_heap heap={timers,0,4};
    assert(mulib_timingwheel_heap_insert(&heap,1,6)&&mulib_timingwheel_heap_insert(&heap,2,2)&&mulib_timingwheel_heap_insert(&heap,3,4));
    assert(mulib_timingwheel_heap_pop(&heap,2,&amount)&&amount==2&&mulib_timingwheel_heap_cancel(&heap,3)&&mulib_timingwheel_heap_pop(&heap,6,&amount)&&amount==1);
    double safety;assert(mulib_safetystock_variable(3,2,4,0,2,&safety)&&safety==8);

}

int main(void){retail();runtime();existing();puts("Intellimart hardening: OK");return 0;}
