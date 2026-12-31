#include <libevt/evt.h>
#include <stdint.h>
static void cb(evt_loop* l,evt_id id,void* p){(void)id;*(uint64_t*)p=evt_now(l);}
int main(void){
    evt_loop* l=evt_loop_new(EVT_VIRTUAL);evt_id id=0;uint64_t x=0;
    if(!l||evt_abi_version()!=LIBEVT_ABI_VERSION||evt_timer_start(l,42,0,cb,&x,&id)||
       evt_advance(l,42)||x!=42||evt_loop_free(l))return 1;
    return 0;
}
