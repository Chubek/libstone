/* GCC LTO example: materialize a native relocatable object, then call the
 * ObjChain linker. GCC and its matching LTO plugin must be installed. */
#include "objchain_plugin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static int link_lto(const ObjChainPluginHost *h,const ObjChainLinkRequest *r,ObjChainError *e) {
    if(r->mode!=OBJCHAIN_LINK_REL && r->mode!=OBJCHAIN_LINK_STATIC) {
        snprintf(e->message,sizeof e->message,"LTO example supports rel and static modes"); return -1;
    }
    size_t len=strlen(r->workdir)+20;
    char *file=malloc(len);
    size_t count=r->option_count+r->input_count+12;
    char **argv=count<r->input_count || count>SIZE_MAX/sizeof(char *)?NULL:calloc(count,sizeof *argv);
    if(!file || !argv) { free(file); free(argv); snprintf(e->message,sizeof e->message,"out of memory"); return -1; }
    snprintf(file,len,"%s/lto.o",r->workdir);
    const char *cc=r->option_count?r->options[0]:"gcc";
    size_t n=0; argv[n++]=(char *)cc;
    for(size_t i=1;i<r->option_count;++i) argv[n++]=(char *)r->options[i];
    argv[n++]="-flto"; argv[n++]="-flinker-output=nolto-rel";
    argv[n++]="-r"; argv[n++]="-nostdlib"; argv[n++]="-fno-pie";
    for(size_t i=0;i<r->input_count;++i) argv[n++]=(char *)r->inputs[i];
    argv[n++]="-o"; argv[n++]=file;
    int rc=h->run(cc,argv,e);
    if(!rc) { const char *inputs[]={file}; rc=h->native_link(r->mode,r->entry,r->output,inputs,1,e); }
    unlink(file); free(file); free(argv); return rc;
}
const ObjChainPlugin *objchain_plugin_init(void) {
    static const ObjChainPlugin plugin={OBJCHAIN_PLUGIN_ABI,"gcc-lto",link_lto}; return &plugin;
}
