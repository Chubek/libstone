#include "../sdk/plugin.h"
#include <string.h>
static int run(const struct wetstone_plugin_host_v1* host,const char* wire,size_t length){
    if(length<4||memcmp(wire,"WIR2",4)!=0)return 2;
    if(!host->spend(host->context,1))return 1;
    return host->publish(host->context,"wire",4,"typed",5)?0:2;
}
static const struct wetstone_plugin_v1 descriptor={WETSTONE_PLUGIN_ABI,"fixture","1",0,0,run};
const struct wetstone_plugin_v1* wetstone_plugin_entry(void){return &descriptor;}
