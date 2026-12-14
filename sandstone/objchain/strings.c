#include "objchain.h"
#include <stdlib.h>
#include <string.h>
char *oc_string(const char *s,OcError *e) {
    size_t n=strlen(s)+1; char *p=malloc(n);
    if(!p) { oc_error(e,"out of memory"); return NULL; }
    return memcpy(p,s,n);
}

#include <errno.h>
#include <inttypes.h>
int oc_u64(const char *s,uint64_t *v) {
    char *end; errno=0;
    if(*s<'0' || *s>'9') return -1;
    uintmax_t n=strtoumax(s,&end,10);
    if(errno || *end || n>UINT64_MAX) return -1;
    *v=(uint64_t)n; return 0;
}
int oc_i64(const char *s,int64_t *v) {
    char *end; errno=0;
    const char *d=*s=='-'?s+1:s;
    if(*d<'0' || *d>'9') return -1;
    intmax_t n=strtoimax(s,&end,10);
    if(errno || *end || n<INT64_MIN || n>INT64_MAX) return -1;
    *v=(int64_t)n; return 0;
}
static int digit(unsigned char c) {
    if(c>='0' && c<='9') return c-'0';
    if(c>='a' && c<='f') return c-'a'+10;
    if(c>='A' && c<='F') return c-'A'+10;
    return -1;
}
int oc_hex(const char *s,OcBytes *b,OcError *e) {
    if(!strcmp(s,"-")) return 0;
    size_t n=strlen(s);
    if(n%2) return oc_error(e,"hex byte strings require pairs of digits");
    size_t start=b->n;
    if(oc_add(b,NULL,n/2,e)) return -1;
    for(size_t i=0;i<n;i+=2) {
        int a=digit((unsigned char)s[i]), c=digit((unsigned char)s[i+1]);
        if(a<0 || c<0) { b->n=start; return oc_error(e,"invalid hex byte string"); }
        b->p[start+i/2]=(unsigned char)(16*a+c);
    }
    return 0;
}
