/* Explicit external compiler-driver backend. User options are forwarded as
 * argv elements; no shell interpolation or automatic fallback. */
#include "objchain_plugin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int link_driver(const ObjChainPluginHost *h,const ObjChainLinkRequest *r,ObjChainError *e) {
    const char *tool=r->option_count?r->options[0]:"cc";
    size_t count=r->option_count+r->input_count+12;
    if(count<r->input_count || count>SIZE_MAX/sizeof(char *)) return -1;
    char **args=calloc(count,sizeof *args);
    if(!args) { snprintf(e->message,sizeof e->message,"out of memory"); return -1; }
    size_t n=0; args[n++]=(char *)tool;
    for(size_t i=1;i<r->option_count;++i) args[n++]=(char *)r->options[i];
    switch(r->mode) {
    case OBJCHAIN_LINK_REL: args[n++]="-r"; args[n++]="-nostdlib"; break;
    case OBJCHAIN_LINK_STATIC: args[n++]="-static"; args[n++]="-nostdlib"; break;
    case OBJCHAIN_LINK_SHARED: args[n++]="-shared"; break;
    case OBJCHAIN_LINK_PIE: args[n++]="-pie"; break;
    case OBJCHAIN_LINK_EXEC: args[n++]="-no-pie"; break;
    }
    if(r->entry && *r->entry) { args[n++]="-e"; args[n++]=(char *)r->entry; }
    for(size_t i=0;i<r->input_count;++i) args[n++]=(char *)r->inputs[i];
    args[n++]="-o"; args[n++]=(char *)r->output;
    int rc=h->run(tool,args,e); free(args); return rc;
}
const ObjChainPlugin *objchain_plugin_init(void) {
    static const ObjChainPlugin p={OBJCHAIN_PLUGIN_ABI,"compiler-driver",link_driver}; return &p;
}
