#define _POSIX_C_SOURCE 200809L
#include "objchain.h"
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
int oc_error(OcError *e,const char *fmt,...) {
    if(e) { va_list v; va_start(v,fmt); vsnprintf(e->text,sizeof e->text,fmt,v); va_end(v); }
    return -1;
}
void *oc_reserve(void *p,size_t *cap,size_t n,size_t width,OcError *e) {
    if(!width || n>OC_MAX/width) { oc_error(e,"allocation limit exceeded"); return NULL; }
    if(n<=*cap) return p;
    size_t c=*cap?*cap:8;
    while(c<n) c*=2;
    if(c>OC_MAX/width) c=n;
    void *q=realloc(p,c*width);
    if(!q) { oc_error(e,"out of memory"); return NULL; }
    *cap=c; return q;
}
int oc_add(OcBytes *b,const void *p,size_t n,OcError *e) {
    if(!n) return 0;
    if(n>OC_MAX-b->n) return oc_error(e,"stream limit exceeded");
    void *q=oc_reserve(b->p,&b->cap,b->n+n,1,e);
    if(!q) return -1;
    b->p=q;
    if(p) memcpy(b->p+b->n,p,n); else memset(b->p+b->n,0,n);
    b->n+=n; return 0;
}
int oc_range(uint64_t n,uint64_t p,uint64_t z) { return p<=n && z<=n-p; }
int oc_alignment(uint64_t a) { return a && a<=OC_MAX && !(a&(a-1)); }
int oc_pad(OcBytes *b,uint64_t a,OcError *e) {
    if(!oc_alignment(a)) return oc_error(e,"invalid alignment");
    return oc_add(b,NULL,(size_t)((0-b->n)&(a-1)),e);
}
int oc_read(const char *path,OcBytes *b,OcError *e) {
    FILE *f=fopen(path,"rb"); unsigned char tmp[16384]; size_t n;
    if(!f) return oc_error(e,"%s: %s",path,strerror(errno));
    while((n=fread(tmp,1,sizeof tmp,f))) {
        if(oc_add(b,tmp,n,e)) { fclose(f); return -1; }
    }
    int bad=ferror(f); fclose(f);
    return bad?oc_error(e,"%s: read failed",path):0;
}
int oc_write_mode(const char *path,const void *p,size_t n,unsigned mode,OcError *e) {
    size_t z=strlen(path);
    if(z>4096) return oc_error(e,"output path too long");
    char *tmp=malloc(z+32);
    if(!tmp) return oc_error(e,"out of memory");
    snprintf(tmp,z+32,"%s.objchain.XXXXXX",path);
    int fd=mkstemp(tmp);
    if(fd<0) { int r=oc_error(e,"%s: %s",path,strerror(errno)); free(tmp); return r; }
    const unsigned char *s=p; int err=0;
    while(n) {
        ssize_t k=write(fd,s,n);
        if(k<0 && errno==EINTR) continue;
        if(k<=0) { err=k<0?errno:EIO; break; }
        s+=k; n-=(size_t)k;
    }
    if(mode && !err && fchmod(fd,(mode_t)mode)) err=errno;
    if(close(fd) && !err) err=errno;
    if(!err && rename(tmp,path)) err=errno;
    if(err) unlink(tmp);
    free(tmp);
    return err?oc_error(e,"%s: %s",path,strerror(err)):0;
}

int oc_write(const char *path,const void *p,size_t n,OcError *e) {
    return oc_write_mode(path,p,n,0,e);
}
