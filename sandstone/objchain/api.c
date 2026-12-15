#include "objchain_api.h"
#include "objchain.h"
#include <stdio.h>

static int finish(int rc,const OcError *internal,ObjChainError *error) {
    if(rc && error)
        snprintf(error->message,sizeof error->message,"%s",
                 internal->text[0]?internal->text:"operation failed");
    return rc? -1:0;
}

static int validate(const char *output,const char *const *inputs,size_t count,
                    OcError *error) {
    if(!output || !*output) return oc_error(error,"output path is required");
    if(!inputs || !count) return oc_error(error,"at least one input is required");
    for(size_t i=0;i<count;++i)
        if(!inputs[i] || !*inputs[i]) return oc_error(error,"input path is required");
    return 0;
}

int objchain_link_relocatable(const char *output,const char *const *inputs,
                             size_t count,ObjChainError *error) {
    OcError e={0};
    if(error) error->message[0]=0;
    int rc=validate(output,inputs,count,&e);
    if(!rc) rc=oc_partial(output,inputs,count,&e);
    return finish(rc,&e,error);
}

int objchain_link_static(const char *output,const char *entry,
                         const char *const *inputs,size_t count,ObjChainError *error) {
    OcError e={0};
    if(error) error->message[0]=0;
    int rc=validate(output,inputs,count,&e);
    if(!rc && (!entry || !*entry)) rc=oc_error(&e,"entry symbol is required");
    if(!rc) rc=oc_static(output,entry,inputs,count,&e);
    return finish(rc,&e,error);
}

int objchain_link_plan(const char *plan,const char *output,ObjChainError *error) {
    OcError e={0};
    if(error) error->message[0]=0;
    int rc=0;
    if(!plan || !*plan) rc=oc_error(&e,"plan path is required");
    else if(!output || !*output) rc=oc_error(&e,"output path is required");
    else rc=oc_link_spec(plan,output,&e);
    return finish(rc,&e,error);
}

int objchain_link_script(const char *script,const char *output,ObjChainError *error) {
    OcError e={0};
    if(error) error->message[0]=0;
    int rc;
    if(!script || !*script) rc=oc_error(&e,"linker script path is required");
    else if(!output || !*output) rc=oc_error(&e,"output path is required");
    else rc=oc_link_script(script,output,&e);
    return finish(rc,&e,error);
}

int objchain_require_exported_function(const char *path,const char *name,ObjChainError *error) {
    OcError e={0};
    if(error) error->message[0]=0;
    int rc;
    if(!path || !*path) rc=oc_error(&e,"shared object path is required");
    else if(!name || !*name) rc=oc_error(&e,"function name is required");
    else rc=oc_elf_require_export(path,name,&e);
    return finish(rc,&e,error);
}
