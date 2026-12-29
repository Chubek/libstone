#include "mulib-actioncache.h"
#include "mulib-compilercmd.h"
#include "mulib-contentstore.h"
#include "mulib-joblease.h"
#include "mulib-lan-discovery.h"
#include "mulib-net-backoff.h"
#include "mulib-net-cidr.h"
#include "mulib-net-heartbeat.h"
#include "mulib-net-replay-window.h"
#include "mulib-net-rtt.h"
#include "mulib-net-udp.h"
#include "mulib-remotebuild.h"
#include "mulib-remoteexec.h"
#include "mulib-resourcebudget.h"
#include "mulib-toolchainfingerprint.h"
#include "mulib-treesync.h"
#include "mulib-workerpool.h"
#include "mulib-worksteal.h"
#include <cassert>
int main() {
    mulib_resourcebudget b{};
    assert(mulib_resourcebudget_init(&b,{2,1024,1024})==0);
    assert(mulib_resourcebudget_take(&b,{1,100,100})==0);
    mulib_joblease lease{};
    assert(mulib_joblease_init(&lease,1,2)==0);
    mulib_net_cidr cidr{};
    assert(mulib_net_cidr_parse(&cidr,"127.0.0.0/8")==0);
    assert(mulib_net_cidr_contains(&cidr,"127.0.0.1"));
    mulib_worksteal q{};
    assert(mulib_worksteal_init(&q,2,2)==0);
    assert(mulib_worksteal_push(&q,0,9)==0);
    uint64_t job=0; size_t from=0;
    assert(mulib_worksteal_take(&q,1,&job,&from)==0&&job==9&&from==0);
    mulib_worksteal_destroy(&q);
    return 0;
}
