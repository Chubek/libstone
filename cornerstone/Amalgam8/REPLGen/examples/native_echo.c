#include <replgen/plugin.h>
static int echo(void* user,const char* args,size_t n,replgen_write_v1 write,void* context){
    (void)user;write(context,args,n);return 0;
}
static const replgen_binding_v1 bindings[]={{"nativeecho",echo}};
static const replgen_plugin_v1 descriptor={REPLGEN_PLUGIN_ABI,sizeof(replgen_plugin_v1),"echo",0,bindings,1,0};
const replgen_plugin_v1* replgen_register_v1(void){return &descriptor;}
