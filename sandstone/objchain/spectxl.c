#include "objchain.h"
#ifdef OBJCHAIN_WITH_XTL
#include <xtl.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t section,type; uint64_t offset; int64_t addend; char *symbol;
} Pending;
typedef struct {
    OcObject object;
    OcIndex sections,symbols;
    Pending *pending; size_t n,cap;
    uint32_t active;
    OcError err;
} Spec;
static int callback_error(Spec *s,Xtl_Interp *i,const char *fallback) {
    Xtl_Obj *message=Xtl_NewStringObj(s->err.text[0]?s->err.text:fallback,-1);
    if(message) { Xtl_SetObjResult(i,message); Xtl_DecrRefCount(message); }
    return XTL_ERROR;
}
static int command(void *ctx,Xtl_Interp *i,int n,Xtl_Obj *const *v) {
    Spec *s=ctx; s->err.text[0]=0;
    const char *a[7]; uint32_t id; uint64_t x,y,z;
    OcObject *o=&s->object;
    if(n<2 || n>7) return callback_error(s,i,"wrong number of ObjChain arguments");
    for(int k=1;k<n;++k) {
        int len;
        a[k]=Xtl_GetStringFromObj(v[k],&len);
        if(!a[k] || len<0 || memchr(a[k],0,(size_t)len))
            return callback_error(s,i,"invalid text argument");
    }
    if(!strcmp(a[1],"target") && n==3) {
        if(strcmp(a[2],"elf64-x86-64")) return callback_error(s,i,"only elf64-x86-64 is supported");
    } else if(!strcmp(a[1],"section") && n==6) {
        if(oc_u64(a[3],&x) || oc_u64(a[4],&y) || oc_u64(a[5],&z) ||
           (x!=SHT_PROGBITS && x!=SHT_NOBITS) || (y & ~(uint64_t)(SHF_WRITE|SHF_ALLOC|SHF_EXECINSTR)) ||
           (y&SHF_WRITE && y&SHF_EXECINSTR))
            return callback_error(s,i,"invalid section attributes");
        if(oc_find(&s->sections,a[2],&id)) return callback_error(s,i,"duplicate section name");
        if(oc_section(o,a[2],(uint32_t)x,y,z,&id,&s->err) ||
           oc_index(&s->sections,o->sec[id].name,id,&s->err)) return callback_error(s,i,"section failed");
        s->active=id;
    } else if(!strcmp(a[1],"bytes") && n==3) {
        if(s->active==OC_UNDEF) return callback_error(s,i,"declare a section first");
        OcBytes b={0}; int bad=oc_hex(a[2],&b,&s->err);
        if(!bad) bad=oc_contents(o,s->active,b.p,b.n,&s->err);
        free(b.p); if(bad) return callback_error(s,i,"invalid section bytes");
    } else if(!strcmp(a[1],"zero") && n==3) {
        if(s->active==OC_UNDEF || oc_u64(a[2],&x) || x>OC_MAX ||
           oc_contents(o,s->active,NULL,(size_t)x,&s->err)) return callback_error(s,i,"invalid zero-fill");
    } else if(!strcmp(a[1],"symbol") && n==6) {
        if(!*a[2] || oc_find(&s->symbols,a[2],&id) ||
           oc_u64(a[3],&x) || oc_u64(a[4],&y) || oc_u64(a[5],&z) ||
           x>STB_WEAK || y>STT_FUNC || s->active==OC_UNDEF)
            return callback_error(s,i,"invalid or duplicate symbol");
        OcSymbol sym={(char *)a[2],s->active,o->sec[s->active].size,z,ELF64_ST_INFO(x,y),0};
        if(oc_symbol(o,sym,&id,&s->err) || oc_index(&s->symbols,o->sym[id].name,id,&s->err))
            return callback_error(s,i,"symbol failed");
    } else if(!strcmp(a[1],"extern") && n==4) {
        if(!*a[2] || oc_find(&s->symbols,a[2],&id) || oc_u64(a[3],&x) || (x!=STB_GLOBAL && x!=STB_WEAK))
            return callback_error(s,i,"invalid or duplicate import");
        if(oc_symbol(o,(OcSymbol){(char *)a[2],OC_UNDEF,0,0,ELF64_ST_INFO(x,STT_NOTYPE),0},&id,&s->err) ||
           oc_index(&s->symbols,o->sym[id].name,id,&s->err)) return callback_error(s,i,"import failed");
    } else if(!strcmp(a[1],"reloc") && n==6) {
        int64_t addend;
        if(s->active==OC_UNDEF || oc_u64(a[2],&x) || oc_u64(a[3],&y) ||
           y>UINT32_MAX || oc_width((uint32_t)y)<0 || !*a[4] || oc_i64(a[5],&addend))
            return callback_error(s,i,"invalid or unsupported relocation");
        void *p=oc_reserve(s->pending,&s->cap,s->n+1,sizeof *s->pending,&s->err);
        if(!p) return callback_error(s,i,"relocation allocation failed");
        s->pending=p;
        char *name=oc_string(a[4],&s->err);
        if(!name) return callback_error(s,i,"relocation name allocation failed");
        s->pending[s->n++]=(Pending){s->active,(uint32_t)y,x,addend,name};
    } else return callback_error(s,i,"unknown ObjChain command or wrong argument count");
    Xtl_ResetResult(i); return XTL_OK;
}

#ifdef OBJCHAIN_EMBED_STDSPEC
#include "objchain_stdspec.h"
#else
static const unsigned char oc_stdspec[]={0};
#endif
int oc_spec_read(const char *path,OcObject *o,OcError *e) {
    Spec s={0}; s.active=OC_UNDEF;
    OcBytes input={0}; int rc=-1; Xtl_Interp *i=NULL;
    if(oc_read(path,&input,e)) goto end;
    if(input.n && memchr(input.p,0,input.n)) { oc_error(e,"%s: embedded NUL",path); goto end; }
    i=Xtl_CreateInterp();
    if(!i) { oc_error(e,"cannot create Xtl interpreter"); goto end; }
    if(Xtl_CreateObjCommand(i,"__objchain",command,&s,NULL)!=XTL_OK ||
       Xtl_Eval(i,(const char *)oc_stdspec)!=XTL_OK) {
        oc_error(e,"ObjChain stdspec: %s",Xtl_GetStringResult(i)); goto end;
    }
    if(input.n && Xtl_EvalEx(i,(const char *)input.p,(int)input.n,0)!=XTL_OK) {
        oc_error(e,"%s:%d: %s",path,Xtl_GetErrorLine(i),Xtl_GetStringResult(i)); goto end;
    }
    for(size_t k=0;k<s.n;++k) {
        Pending p=s.pending[k]; uint32_t id;
        if(!oc_find(&s.symbols,p.symbol,&id)) { oc_error(e,"undeclared symbol: %s",p.symbol); goto end; }
        if(oc_reloc(&s.object,(OcReloc){p.section,id,p.type,p.offset,p.addend},e)) goto end;
    }
    if(!s.object.ns) { oc_error(e,"%s: no section declarations",path); goto end; }
    if(oc_check(&s.object,e)) goto end;
    *o=s.object; s.object=(OcObject){0}; rc=0;
end:
    if(i) Xtl_DeleteInterp(i);
    for(size_t k=0;k<s.n;++k) free(s.pending[k].symbol);
    free(s.pending); free(s.sections.p); free(s.symbols.p); free(input.p);
    oc_free(&s.object); return rc;
}
#else
int oc_spec_read(const char *path,OcObject *o,OcError *e) {
    (void)path; (void)o;
    return oc_error(e,"Xtl support is not built; configure with OBJCHAIN_WITH_XTL=ON");
}
#endif

#ifdef OBJCHAIN_WITH_XTL
typedef struct {
    const char *path;
    char *entry;
    char **inputs;
    size_t n,cap;
    int mode;
    OcError err;
} LinkPlan;
static int plan_command(void *ctx,Xtl_Interp *i,int n,Xtl_Obj *const *v) {
    LinkPlan *p=ctx;
    const char *error="expected a link command and one argument";
    if(n==3) {
        int len;
        const char *cmd=Xtl_GetString(v[1]), *arg=Xtl_GetStringFromObj(v[2],&len);
        error="invalid argument or repeated link option";
        if(arg && len>0 && !memchr(arg,0,(size_t)len)) {
            if(!strcmp(cmd,"mode") && !p->mode) {
                if(!strcmp(arg,"relocatable")) p->mode=1;
                else if(!strcmp(arg,"static")) p->mode=2;
                else goto fail;
            } else if(!strcmp(cmd,"entry") && !p->entry) {
                p->entry=oc_string(arg,&p->err);
                if(!p->entry) { error=p->err.text; goto fail; }
            } else if(!strcmp(cmd,"input")) {
                void *v2=oc_reserve(p->inputs,&p->cap,p->n+1,sizeof *p->inputs,&p->err);
                if(!v2) { error=p->err.text; goto fail; }
                p->inputs=v2;
                char *path=oc_plan_path(p->path,arg,&p->err);
                if(!path) { error=p->err.text; goto fail; }
                p->inputs[p->n++]=path;
            } else goto fail;
            Xtl_ResetResult(i); return XTL_OK;
        }
    }
fail: {
        Xtl_Obj *msg=Xtl_NewStringObj(error,-1);
        if(msg) { Xtl_SetObjResult(i,msg); Xtl_DecrRefCount(msg); }
        return XTL_ERROR;
    }
}
int oc_link_spec(const char *script,const char *output,OcError *e) {
    LinkPlan p={.path=script};
    OcBytes input={0}; int rc=-1; Xtl_Interp *i=NULL;
    if(oc_read(script,&input,e)) goto end;
    if(input.n && memchr(input.p,0,input.n)) { oc_error(e,"%s: embedded NUL",script); goto end; }
    i=Xtl_CreateInterp();
    if(!i) { oc_error(e,"cannot create Xtl interpreter"); goto end; }
    if(Xtl_CreateObjCommand(i,"__objchain_link",plan_command,&p,NULL)!=XTL_OK ||
       Xtl_Eval(i,(const char *)oc_stdspec)!=XTL_OK) {
        oc_error(e,"ObjChain link stdspec: %s",Xtl_GetStringResult(i)); goto end;
    }
    if(input.n && Xtl_EvalEx(i,(const char *)input.p,(int)input.n,0)!=XTL_OK) {
        oc_error(e,"%s:%d: %s",script,Xtl_GetErrorLine(i),Xtl_GetStringResult(i)); goto end;
    }
    if(!p.mode || !p.n || (p.mode==1 && p.entry)) {
        oc_error(e,"link plan requires mode and inputs; entry is static-only"); goto end;
    }
    if(p.mode==1) rc=oc_partial(output,(const char *const *)p.inputs,p.n,e);
    else rc=oc_static(output,p.entry?p.entry:"_start",(const char *const *)p.inputs,p.n,e);
end:
    if(i) Xtl_DeleteInterp(i);
    for(size_t k=0;k<p.n;++k) free(p.inputs[k]);
    free(p.inputs); free(p.entry); free(input.p); return rc;
}
#else
int oc_link_spec(const char *script,const char *output,OcError *e) {
    (void)script; (void)output;
    return oc_error(e,"Xtl support is not built; configure with OBJCHAIN_WITH_XTL=ON");
}
#endif
