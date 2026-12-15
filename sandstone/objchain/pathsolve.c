#define _POSIX_C_SOURCE 200809L
#include "objchain.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* Resolve plan inputs relative to the script's containing directory. Do not
 * canonicalize symlinks or claim this is a filesystem sandbox. */
char *oc_plan_path(const char *plan,const char *input,OcError *e) {
    if(!*input) { oc_error(e,"empty input path"); return NULL; }
    if(*input=='/') return oc_string(input,e);
    const char *slash=strrchr(plan,'/');
    size_t dir=slash?(size_t)(slash-plan+1):0, n=strlen(input);
    if(dir+n>4096) { oc_error(e,"plan input path too long"); return NULL; }
    char *result=malloc(dir+n+1);
    if(!result) { oc_error(e,"out of memory"); return NULL; }
    memcpy(result,plan,dir); memcpy(result+dir,input,n+1);
    return result;
}

int oc_plan_mode(OcLinkPlan *plan,const char *mode,OcError *error)
{
    if(plan->mode) return oc_error(error,"link mode was already set");
    if(!strcmp(mode,"relocatable")) plan->mode=OC_PLAN_RELOCATABLE;
    else if(!strcmp(mode,"static")) plan->mode=OC_PLAN_STATIC;
    else return oc_error(error,"unknown link mode '%s'",mode);
    return 0;
}

int oc_plan_entry(OcLinkPlan *plan,const char *entry,OcError *error)
{
    if(!*entry || plan->entry) return oc_error(error,"empty or repeated entry symbol");
    plan->entry=oc_string(entry,error);
    return plan->entry?0:-1;
}

int oc_plan_input(OcLinkPlan *plan,const char *name,int library,OcError *error)
{
    const char *basename=name+(*name==':');
    if(library && (!*basename || strchr(basename,'/') ||
                   !strcmp(basename,".") || !strcmp(basename,"..")))
        return oc_error(error,"invalid library name '%s'",name);
    void *inputs=oc_reserve(plan->inputs,&plan->input_capacity,
                            plan->input_count+1,sizeof *plan->inputs,error);
    if(!inputs) return -1;
    plan->inputs=inputs;
    char *item=library?oc_string(name,error):oc_plan_path(plan->path,name,error);
    if(!item) return -1;
    plan->inputs[plan->input_count++]=(OcPlanInput){item,library};
    return 0;
}

int oc_plan_search(OcLinkPlan *plan,const char *directory,OcError *error)
{
    void *dirs=oc_reserve(plan->search_dirs,&plan->dir_capacity,
                          plan->dir_count+1,sizeof *plan->search_dirs,error);
    if(!dirs) return -1;
    plan->search_dirs=dirs;
    char *path=oc_plan_path(plan->path,directory,error);
    if(!path) return -1;
    plan->search_dirs[plan->dir_count++]=path;
    return 0;
}

static char *find_library(const OcLinkPlan *plan,const char *name,OcError *error)
{
    char filename[4097];
    int exact=*name==':';
    int length=snprintf(filename,sizeof filename,exact?"%s":"lib%s.a",name+exact);
    if(length<0 || (size_t)length>=sizeof filename) {
        oc_error(error,"library name is too long");
        return NULL;
    }
    for(size_t i=0;i<plan->dir_count;++i) {
        char path[4097];
        length=snprintf(path,sizeof path,"%s/%s",plan->search_dirs[i],filename);
        if(length<0 || (size_t)length>=sizeof path) {
            oc_error(error,"library path is too long");
            return NULL;
        }
        struct stat info;
        if(!stat(path,&info)) {
            if(S_ISREG(info.st_mode)) return oc_string(path,error);
        } else if(errno!=ENOENT && errno!=ENOTDIR) {
            oc_error(error,"%s: %s",path,strerror(errno));
            return NULL;
        }
    }
    char *local=oc_plan_path(plan->path,filename,error);
    if(!local) return NULL;
    struct stat info;
    if(!stat(local,&info)) {
        if(S_ISREG(info.st_mode)) return local;
    } else if(errno!=ENOENT && errno!=ENOTDIR) {
        oc_error(error,"%s: %s",local,strerror(errno));
        free(local);
        return NULL;
    }
    free(local);
    oc_error(error,"library '%s' was not found",name);
    return NULL;
}

int oc_plan_link(const OcLinkPlan *plan,const char *output,OcError *error)
{
    if(!plan->mode || !plan->input_count || (plan->mode==OC_PLAN_RELOCATABLE && plan->entry))
        return oc_error(error,"link plan requires mode and inputs; entry is static-only");
    const char **inputs=calloc(plan->input_count,sizeof *inputs);
    if(!inputs) return oc_error(error,"out of memory");
    int rc=-1;
    for(size_t i=0;i<plan->input_count;++i) {
        const OcPlanInput *input=plan->inputs+i;
        inputs[i]=input->library?find_library(plan,input->name,error):input->name;
        if(!inputs[i]) goto done;
    }
    if(plan->mode==OC_PLAN_RELOCATABLE)
        rc=oc_partial(output,inputs,plan->input_count,error);
    else
        rc=oc_static(output,plan->entry?plan->entry:"_start",inputs,plan->input_count,error);
done:
    for(size_t i=0;i<plan->input_count;++i)
        if(plan->inputs[i].library) free((void *)inputs[i]);
    free(inputs);
    return rc;
}

void oc_plan_free(OcLinkPlan *plan)
{
    for(size_t i=0;i<plan->input_count;++i) free(plan->inputs[i].name);
    for(size_t i=0;i<plan->dir_count;++i) free(plan->search_dirs[i]);
    free(plan->inputs);
    free(plan->search_dirs);
    free(plan->entry);
}
