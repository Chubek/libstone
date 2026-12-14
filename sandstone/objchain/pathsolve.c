#include "objchain.h"
#include <stdlib.h>
#include <string.h>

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
