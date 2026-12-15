#include "objchain.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
/* A bounded, nonrecursive parser for the versioned interchange format. */
typedef struct { char *p; OcBytes atom; } Reader;
static void ws(Reader *r) { while(isspace((unsigned char)*r->p)) ++r->p; }
static int punct(Reader *r,char c) {
    ws(r); if(*r->p!=c) return 0;
    ++r->p; return 1;
}
static const char *atom(Reader *r,OcError *e) {
    ws(r); char *start=r->p;
    while(*r->p && *r->p!='(' && *r->p!=')' && !isspace((unsigned char)*r->p)) ++r->p;
    r->atom.n=0;
    if(r->p==start || oc_add(&r->atom,start,(size_t)(r->p-start),e) ||
       oc_add(&r->atom,NULL,1,e)) return NULL;
    return (const char *)r->atom.p;
}
static int u(Reader *r,uint64_t *v,OcError *e) {
    const char *s=atom(r,e); return !s || oc_u64(s,v);
}
static int h(Reader *r,OcBytes *v,OcError *e) {
    const char *s=atom(r,e); return !s || oc_hex(s,v,e);
}
int oc_sexp_read(const char *path,OcObject *o,OcError *e) {
    OcBytes input={0},name={0},data={0}; Reader r={0}; OcObject tmp={0}; int rc=-1;
    if(oc_read(path,&input,e)) goto end;
    if((input.n && memchr(input.p,0,input.n)) || oc_add(&input,NULL,1,e)) goto syntax;
    r.p=(char *)input.p;
    const char *s;
    if(!punct(&r,'(') || !(s=atom(&r,e)) || strcmp(s,"objchain") ||
       !(s=atom(&r,e))) goto syntax;
    if(!strcmp(s,"2")) {
        uint64_t flags;
        if(!(s=atom(&r,e)) || !(tmp.machine=oc_target_machine(s)) ||
           u(&r,&flags,e) || flags>UINT32_MAX) goto syntax;
        tmp.elf_flags=(uint32_t)flags;
    } else if(strcmp(s,"1")) goto syntax;
    while(punct(&r,'(')) {
        uint64_t a,b,c,d,f; uint32_t id;
        name.n=0; data.n=0;
        if(!(s=atom(&r,e))) goto syntax;
        if(!strcmp(s,"section")) {
            if(u(&r,&a,e) || u(&r,&b,e) || u(&r,&c,e) || u(&r,&d,e) || u(&r,&f,e) ||
               a>UINT32_MAX || d>OC_MAX || h(&r,&name,e) || h(&r,&data,e) ||
               (name.n && memchr(name.p,0,name.n)) ||
               (a==SHT_NOBITS?data.n!=0:data.n!=d) || oc_add(&name,NULL,1,e)) goto syntax;
            if(oc_section(&tmp,(char *)name.p,(uint32_t)a,b,c,&id,e) ||
               oc_contents(&tmp,id,data.n?data.p:NULL,(size_t)d,e)) goto end;
            tmp.sec[id].entsize=f;
        } else if(!strcmp(s,"symbol")) {
            if(u(&r,&a,e) || u(&r,&b,e) || u(&r,&c,e) || u(&r,&d,e) || u(&r,&f,e) ||
               a>UINT32_MAX || d>255 || f>3 || h(&r,&name,e) ||
               (name.n && memchr(name.p,0,name.n)) || oc_add(&name,NULL,1,e)) goto syntax;
            if(oc_symbol(&tmp,(OcSymbol){(char *)name.p,(uint32_t)a,b,c,(unsigned char)d,(unsigned char)f},&id,e)) goto end;
        } else if(!strcmp(s,"reloc")) {
            int64_t add;
            if(u(&r,&a,e) || u(&r,&b,e) || u(&r,&c,e) || u(&r,&d,e) ||
               a>UINT32_MAX || b>UINT32_MAX || c>UINT32_MAX ||
               !(s=atom(&r,e)) || oc_i64(s,&add)) goto syntax;
            if(oc_reloc(&tmp,(OcReloc){(uint32_t)a,(uint32_t)b,(uint32_t)c,d,add},e)) goto end;
        } else goto syntax;
        if(!punct(&r,')')) goto syntax;
    }
    if(!punct(&r,')')) goto syntax;
    ws(&r); if(*r.p) goto syntax;
    if(oc_check(&tmp,e)) goto end;
    *o=tmp; tmp=(OcObject){0}; rc=0; goto end;
syntax: oc_error(e,"%s: invalid ObjChain S-expression at byte %zu",path,r.p?(size_t)(r.p-(char *)input.p):0);
end: free(input.p); free(name.p); free(data.p); free(r.atom.p); oc_free(&tmp); return rc;
}
