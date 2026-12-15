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
    OcDwarfBuilder dwarf;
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
    if(!strcmp(a[1],"target") && (n==3 || n==4)) {
        uint16_t machine=oc_target_machine(a[2]);
        x=0;
        if(!machine || (n==4 && (oc_u64(a[3],&x) || x>UINT32_MAX)))
            return callback_error(s,i,"unsupported target or invalid ELF flags");
        if(o->ns && (machine!=(o->machine?o->machine:EM_X86_64) || x!=o->elf_flags))
            return callback_error(s,i,"select the target before declaring sections");
        o->machine=machine;
        o->elf_flags=(uint32_t)x;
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
    } else if(!strcmp(a[1],"loc") && n==5) {
        if(s->active==OC_UNDEF) return callback_error(s,i,"declare a code section first");
        if(oc_u64(a[3],&x) || x>UINT32_MAX || oc_u64(a[4],&y) || y>UINT32_MAX)
            return callback_error(s,i,"invalid DWARF source line or column");
        if(oc_dwarf_loc(&s->dwarf,o,s->active,o->sec[s->active].size,a[2],
                        (uint32_t)x,(uint32_t)y,&s->err))
            return callback_error(s,i,"invalid DWARF location");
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
        uint32_t type;
        if(oc_target_reloc_code(o->machine,a[3],&type)) {
            if(oc_u64(a[3],&y) || y>UINT32_MAX)
                return callback_error(s,i,"invalid or unsupported relocation");
            type=(uint32_t)y;
        }
        if(!oc_target_reloc_declarable(o->machine,type) ||
           s->active==OC_UNDEF || oc_u64(a[2],&x) || !*a[4] || oc_i64(a[5],&addend))
            return callback_error(s,i,"invalid or unsupported relocation");
        void *p=oc_reserve(s->pending,&s->cap,s->n+1,sizeof *s->pending,&s->err);
        if(!p) return callback_error(s,i,"relocation allocation failed");
        s->pending=p;
        char *name=oc_string(a[4],&s->err);
        if(!name) return callback_error(s,i,"relocation name allocation failed");
        s->pending[s->n++]=(Pending){s->active,type,x,addend,name};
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
    if(oc_dwarf_emit(&s.dwarf,&s.object,e) || oc_check(&s.object,e)) goto end;
    *o=s.object; s.object=(OcObject){0}; rc=0;
end:
    if(i) Xtl_DeleteInterp(i);
    for(size_t k=0;k<s.n;++k) free(s.pending[k].symbol);
    free(s.pending); free(s.sections.p); free(s.symbols.p); free(input.p);
    oc_dwarf_free(&s.dwarf);
    oc_free(&s.object); return rc;
}
#else
int oc_spec_read(const char *path,OcObject *o,OcError *e) {
    (void)path; (void)o;
    return oc_error(e,"Xtl support is not built; configure with OBJCHAIN_WITH_XTL=ON");
}
#endif

#ifdef OBJCHAIN_WITH_XTL
static int plan_command(void *ctx,Xtl_Interp *i,int n,Xtl_Obj *const *v) {
    OcLinkPlan *p=ctx;
    OcError err={0};
    const char *error="expected a link command and one argument";
    if(n==3) {
        int len;
        const char *cmd=Xtl_GetString(v[1]), *arg=Xtl_GetStringFromObj(v[2],&len);
        error="empty or invalid link argument";
        if(arg && len>0 && !memchr(arg,0,(size_t)len)) {
            int rc;
            if(!strcmp(cmd,"mode")) rc=oc_plan_mode(p,arg,&err);
            else if(!strcmp(cmd,"entry")) rc=oc_plan_entry(p,arg,&err);
            else if(!strcmp(cmd,"input")) rc=oc_plan_input(p,arg,0,&err);
            else if(!strcmp(cmd,"library")) rc=oc_plan_input(p,arg,1,&err);
            else if(!strcmp(cmd,"search-dir")) rc=oc_plan_search(p,arg,&err);
            else rc=oc_error(&err,"unknown link command");
            if(!rc) { Xtl_ResetResult(i); return XTL_OK; }
            error=err.text;
        }
    }
    Xtl_Obj *msg=Xtl_NewStringObj(error,-1);
    if(msg) { Xtl_SetObjResult(i,msg); Xtl_DecrRefCount(msg); }
    return XTL_ERROR;
}
int oc_link_spec(const char *script,const char *output,OcError *e) {
    OcLinkPlan p={.path=script};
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
    rc=oc_plan_link(&p,output,e);
 end:
    if(i) Xtl_DeleteInterp(i);
    oc_plan_free(&p);
    free(input.p); return rc;
}
#else
int oc_link_spec(const char *script,const char *output,OcError *e) {
    (void)script; (void)output;
    return oc_error(e,"Xtl support is not built; configure with OBJCHAIN_WITH_XTL=ON");
}
#endif
