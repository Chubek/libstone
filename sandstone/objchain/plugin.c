#define _XOPEN_SOURCE 700
#include "sdk_internal.h"
#include "objchain_plugin.h"
#include <dlfcn.h>
#include <errno.h>
#include <ftw.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int run(const char *tool,char *const argv[],ObjChainError *error) {
    OcError e={0};
    int rc=(!tool || !*tool || !argv || !argv[0])?oc_error(&e,"invalid tool invocation"):
        oc_host_link(tool,argv,&e);
    return oc_sdk_result(rc,&e,error);
}
static int native_link(ObjChainLinkMode mode,const char *entry,const char *out,
                       const char *const *inputs,size_t count,ObjChainError *error) {
    if(mode==OBJCHAIN_LINK_REL) return objchain_link_relocatable(out,inputs,count,error);
    if(mode==OBJCHAIN_LINK_STATIC) return objchain_link_static(out,entry,inputs,count,error);
    OcError e={0}; return oc_sdk_result(oc_error(&e,"mode requires external linker"),&e,error);
}
static int remove_file(const char *path,const struct stat *st,int flag,struct FTW *pos) {
    (void)st; (void)flag; (void)pos; return remove(path);
}
int objchain_plugin_link(const char *path,ObjChainLinkMode mode,const char *entry,const char *output,
                         const char *const *inputs,size_t n,const char *const *options,size_t no,
                         ObjChainError *error) {
    OcError e={0}; ObjChainError plug_error={{0}};
    int rc=-1, staged=0; char *dir=NULL,*temp=NULL; void *handle=NULL;
    if(!path || !*path || !output || !*output || (!n && !no) ||
       (n && !inputs) || (no && !options) ||
       mode<OBJCHAIN_LINK_REL || mode>OBJCHAIN_LINK_EXEC ||
       (mode==OBJCHAIN_LINK_STATIC && (!entry || !*entry))) {
        oc_error(&e,"invalid plugin link request"); goto done;
    }
    for(size_t i=0;i<n;++i) if(!inputs[i] || !*inputs[i]) {
        oc_error(&e,"invalid input path"); goto done;
    }
    for(size_t i=0;i<no;++i) if(!options[i]) {
        oc_error(&e,"invalid option"); goto done;
    }
    handle=dlopen(path,RTLD_NOW|RTLD_LOCAL);
    if(!handle) { oc_error(&e,"cannot load plugin: %s",dlerror()); goto done; }
    dlerror();
    void *sym=dlsym(handle,"objchain_plugin_init");
    const char *loader_error=dlerror();
    if(loader_error || !sym) { oc_error(&e,"plugin has no objchain_plugin_init"); goto done; }
    ObjChainPluginInit init=NULL;
    /* POSIX specifies that dlsym can return function pointers. */
    _Static_assert(sizeof init==sizeof sym,"unsupported function pointer representation");
    memcpy(&init,&sym,sizeof init);
    const ObjChainPlugin *plugin=init();
    if(!plugin || plugin->abi_version!=OBJCHAIN_PLUGIN_ABI || !plugin->name || !plugin->link) {
        oc_error(&e,"incompatible ObjChain plugin ABI"); goto done;
    }
    /* Stage beside the destination for an atomic rename, preserving any
       existing output on plugin failure. */
    size_t plen=strlen(output);
    if(plen>OC_MAX-64) { oc_error(&e,"output path too long"); goto done; }
    dir=malloc(plen+32); temp=malloc(plen+48);
    if(!dir || !temp) { oc_error(&e,"out of memory"); goto done; }
    const char *slash=strrchr(output,'/');
    size_t prefix=slash?(size_t)(slash-output+1):0;
    size_t offset=0;
    /* A tool can interpret leading '-' and '@' as options or response files. */
    if(prefix && (*output=='-' || *output=='@')) {
        memcpy(dir,"./",2); offset=2;
    }
    memcpy(dir+offset,output,prefix); strcpy(dir+offset+prefix,".objchain-plugin-XXXXXX");
    if(!mkdtemp(dir)) { oc_error(&e,"cannot stage plugin output: %s",strerror(errno)); free(dir); dir=NULL; goto done; }
    staged=1;
    snprintf(temp,plen+48,"%s/output",dir);
    const ObjChainPluginHost host={OBJCHAIN_PLUGIN_ABI,run,native_link};
    const ObjChainLinkRequest req={mode,entry,temp,dir,inputs,n,options,no};
    if(plugin->link(&host,&req,&plug_error)) {
        plug_error.message[sizeof plug_error.message-1]=0;
        oc_error(&e,"%s: %s",plugin->name,plug_error.message[0]?plug_error.message:"link failed"); goto done;
    }
    struct stat st;
    if(lstat(temp,&st) || !S_ISREG(st.st_mode) || !st.st_size) {
        oc_error(&e,"plugin did not produce a regular nonempty output"); goto done;
    }
    if(lstat(output,&st)==0) {
        if(!S_ISREG(st.st_mode) && !S_ISLNK(st.st_mode)) {
            oc_error(&e,"cannot publish plugin output: destination is not a regular file or symlink");
            goto done;
        }
    } else if(errno!=ENOENT) {
        oc_error(&e,"cannot inspect plugin output destination: %s",strerror(errno)); goto done;
    }
    if(rename(temp,output)) { oc_error(&e,"cannot publish plugin output: %s",strerror(errno)); goto done; }
    rc=0;
done:
    if(handle) dlclose(handle);
    if(staged) nftw(dir,remove_file,16,FTW_DEPTH|FTW_PHYS);
    free(dir); free(temp);
    return oc_sdk_result(rc,&e,error);
}
