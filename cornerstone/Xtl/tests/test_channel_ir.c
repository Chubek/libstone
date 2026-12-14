#include "../src/ir/channel.h"
#include <assert.h>

typedef struct {
    int done, blocked, fail, transfers, drains, block_after_transfer;
} Fixture;

static int complete(void *p) { return ((Fixture *)p)->done; }
static int drain(void *p) {
    Fixture *f = p;
    f->drains++;
    return f->fail ? -1 : !f->blocked;
}
static int transfer(void *p) {
    Fixture *f = p;
    f->transfers++;
    if (f->block_after_transfer) f->blocked = 1;
    return 0;
}

int main(void) {
    const Xtl_ChannelActions actions = {complete, drain, transfer};
    Xtl_ChannelMachine machine;
    Fixture f = {0};
    Xtl_ChannelLower(&machine, Xtl_ChannelCopyProgram());
    f.blocked = 1;
    assert(!Xtl_ChannelResume(&machine, &actions, &f));
    assert(f.transfers == 0);
    f.blocked = 0;
    assert(!Xtl_ChannelResume(&machine, &actions, &f));
    assert(f.transfers == 1);
    f.blocked = 1;
    assert(!Xtl_ChannelResume(&machine, &actions, &f));
    assert(f.transfers == 1);
    f.blocked = 0;
    f.fail = 1;
    assert(Xtl_ChannelResume(&machine, &actions, &f));
    assert(f.transfers == 1);
    f = (Fixture){.done = 1};
    Xtl_ChannelLower(&machine, Xtl_ChannelCopyProgram());
    assert(Xtl_ChannelResume(&machine, &actions, &f));
    assert(f.drains == 0 && f.transfers == 0);
    f = (Fixture){.block_after_transfer = 1};
    assert(Xtl_ChannelLower(&machine, Xtl_ChannelCopyProgram()));
    assert(!Xtl_ChannelResume(&machine, &actions, &f));
    assert(f.transfers == 1);
    f.blocked = 0;
    f.done = 1;
    assert(Xtl_ChannelResume(&machine, &actions, &f));
    assert(f.transfers == 1);
    const Xtl_ChannelInstruction bad[] = {{XTL_CH_YIELD, 1}};
    const Xtl_ChannelProgram invalid = {bad, 1};
    assert(!Xtl_ChannelLower(&machine, &invalid));
    return 0;
}
