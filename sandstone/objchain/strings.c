#include "objchain.h"
#include <stdlib.h>
#include <string.h>
char *oc_string(const char *s,OcError *e) {
    size_t n=strlen(s)+1; char *p=malloc(n);
    if(!p) { oc_error(e,"out of memory"); return NULL; }
    return memcpy(p,s,n);
}
