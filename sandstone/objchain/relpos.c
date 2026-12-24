#include "objchain.h"
#include <ar.h>
#include <stdlib.h>
#include <string.h>

/* Keep input contributions distinct; final section layout is the host
 * linker's job. Only symbol indices, not section offsets, are rewritten. */
int oc_transfer_object(OcObject *out,OcIndex *names,const OcObject *in,OcError *e) {
    uint32_t *map=calloc(in->ny+1,sizeof *map);
    uint32_t *sections=calloc(in->ns+1,sizeof *sections);
    if(!map || !sections) {
        free(map); free(sections);
        return oc_error(e,"out of memory");
    }
    int rc=-1;
    uint32_t attrs=OC_UNDEF;
    if(out->machine==EM_RISCV)
        for(size_t j=0;j<out->ns;++j)
            if(out->sec[j].type==SHT_RISCV_ATTRIBUTES) { attrs=(uint32_t)j; break; }
    for(size_t j=0;j<in->ns;++j) {
        const OcSection *s=in->sec+j; uint32_t id;
        if(out->machine==EM_RISCV && s->type==SHT_RISCV_ATTRIBUTES && attrs!=OC_UNDEF) {
            const OcSection *prior=out->sec+attrs;
            if(prior->flags!=s->flags || prior->align!=s->align || prior->entsize!=s->entsize ||
               prior->b.n!=s->b.n || strcmp(prior->name,s->name) ||
               (s->b.n && memcmp(prior->b.p,s->b.p,s->b.n))) {
                oc_error(e,"partial link cannot merge differing RISC-V attributes"); goto done;
            }
            sections[j]=attrs;
            continue;
        }
        if(oc_section(out,s->name,s->type,s->flags,s->align,&id,e) ||
           oc_contents(out,id,s->b.p,(size_t)s->size,e)) goto done;
        out->sec[id].entsize=s->entsize;
        sections[j]=id;
        if(out->machine==EM_RISCV && s->type==SHT_RISCV_ATTRIBUTES) attrs=id;
    }
    for(size_t j=0;j<in->ny;++j) {
        OcSymbol s=in->sym[j];
        if(s.section<in->ns) s.section=sections[s.section];
        unsigned bind=ELF64_ST_BIND(s.info);
        if(bind==STB_LOCAL) {
            if(oc_symbol(out,s,&map[j],e)) goto done;
            continue;
        }
        if((bind!=STB_GLOBAL && bind!=STB_WEAK) || !*s.name) {
            oc_error(e,"unsupported binding on symbol '%s'",s.name); goto done;
        }
        if(!oc_find(names,s.name,&map[j])) {
            if(oc_symbol(out,s,&map[j],e) ||
               oc_index(names,out->sym[map[j]].name,map[j],e)) goto done;
            continue;
        }
        OcSymbol *prev=out->sym+map[j];
        unsigned oldbind=ELF64_ST_BIND(prev->info);
        int defined=s.section!=OC_UNDEF, olddef=prev->section!=OC_UNDEF;
        int common=s.section==OC_COMMON, oldcommon=prev->section==OC_COMMON;
        if(defined && olddef && !common && !oldcommon && bind==STB_GLOBAL && oldbind==STB_GLOBAL) {
            oc_error(e,"duplicate strong definition: %s",s.name); goto done;
        }
        /* Non-default ELF visibility is ordered from most to least
         * restrictive: INTERNAL, HIDDEN, PROTECTED.  A reference can make
         * the resolved definition more restrictive than its own visibility. */
        unsigned char vis=!s.vis?prev->vis:!prev->vis?s.vis:
                          s.vis<prev->vis?s.vis:prev->vis;
        if(common && oldcommon) {
            if(s.value>prev->value) prev->value=s.value;
            if(s.size>prev->size) prev->size=s.size;
        } else if((defined && (!olddef ||
                   (!common && oldcommon && bind==STB_GLOBAL) ||
                   (bind==STB_GLOBAL && oldbind==STB_WEAK))) ||
           (!defined && !olddef && bind==STB_GLOBAL && oldbind==STB_WEAK)) {
            s.name=prev->name; *prev=s;
        }
        prev->vis=vis;
    }
    for(size_t j=0;j<in->nr;++j) {
        OcReloc r=in->rel[j]; r.section=sections[r.section];
        if(r.symbol!=OC_UNDEF) r.symbol=map[r.symbol];
        if(oc_reloc(out,r,e)) goto done;
    }
    rc=0;
 done: free(map); free(sections); return rc;
}
static int transfer_bytes(OcObject *out,OcIndex *names,const char *path,
                          const OcBytes *bytes,OcError *error)
{
    OcObject input={0};
    int rc=oc_elf_read_bytes(path,bytes,&input,error);
    if(!rc && !out->machine) {
        out->machine=input.machine;
        out->elf_flags=input.elf_flags;
    }
    if(!rc && (input.machine!=out->machine || input.elf_flags!=out->elf_flags))
        rc=oc_error(error,"%s: ELF target or ABI flags differ from first input",path);
    if(!rc) rc=oc_transfer_object(out,names,&input,error);
    oc_free(&input);
    return rc;
}

static int unresolved(const OcObject *out,const OcIndex *names,const char *name,const char *entry)
{
    uint32_t id;
    const int is_entry=entry && !strcmp(name,entry);
    if(!oc_find(names,name,&id))
        return is_entry;
    const OcSymbol *symbol=out->sym+id;
    return symbol->section==OC_UNDEF && (is_entry || ELF64_ST_BIND(symbol->info)==STB_GLOBAL);
}

static int transfer_archive(OcObject *out,OcIndex *names,const char *path,
                            const OcBytes *bytes,const char *entry,OcError *error)
{
    OcArchive archive={0};
    unsigned char *selected=NULL;
    int rc=-1;
    if(oc_archive_open(&archive,bytes,path,error)) goto done;
    if(archive.symbol_count) {
        selected=calloc(archive.member_count,1);
        if(!selected) { oc_error(error,"out of memory"); goto done; }
    }
    int changed;
    do {
        changed=0;
        for(size_t i=0;i<archive.symbol_count;++i) {
            const OcArchiveSymbol *symbol=archive.symbols+i;
            if(selected[symbol->member] || !unresolved(out,names,symbol->name,entry))
                continue;
            OcBytes member;
            if(oc_archive_member(&archive,symbol->member,&member)) {
                oc_error(error,"%s: invalid archive member for '%s'",path,symbol->name);
                goto done;
            }
            char label[256];
            snprintf(label,sizeof label,"%.150s (archive member for %.70s)",path,symbol->name);
            if(transfer_bytes(out,names,label,&member,error)) goto done;
            if(unresolved(out,names,symbol->name,entry)) {
                oc_error(error,"%s: archive index names a symbol the member does not define",label);
                goto done;
            }
            selected[symbol->member]=1;
            changed=1;
        }
    } while(changed);
    rc=0;
done:
    free(selected);
    oc_archive_free(&archive);
    return rc;
}

int oc_combine(OcObject *result,const char *const *inputs,size_t n,const char *entry,OcError *e) {
    OcObject out={0}; OcIndex names={0}; int rc=-1;
    if(!n) return oc_error(e,"partial link needs at least one object");
    for(size_t i=0;i<n;++i) {
        const char *path=inputs[i];
        OcBytes bytes={0};
        int fail=oc_read(path,&bytes,e);
        if(!fail) {
            if(bytes.n>=SARMAG && !memcmp(bytes.p,ARMAG,SARMAG))
                fail=transfer_archive(&out,&names,path,&bytes,entry,e);
            else if(bytes.n>=SARMAG && !memcmp(bytes.p,"!<thin>\n",SARMAG))
                fail=oc_error(e,"%s: thin archives are not supported",path);
            else
                fail=transfer_bytes(&out,&names,path,&bytes,e);
        }
        free(bytes.p);
        if(fail) goto done;
    }
    if(!out.machine) { oc_error(e,"no ELF objects selected for link"); goto done; }
    /* A downstream linker can use just one stack marker from a partial
     * object. Give every marker the same permission if any input requested
     * an executable stack. Section and symbol indices stay unchanged. */
    int exec_stack=0;
    for(size_t i=0;i<out.ns;++i)
        if((out.sec[i].flags&SHF_EXECINSTR) && !strcmp(out.sec[i].name,".note.GNU-stack")) {
            exec_stack=1;
            break;
        }
    if(exec_stack)
        for(size_t i=0;i<out.ns;++i)
            if(!strcmp(out.sec[i].name,".note.GNU-stack"))
                out.sec[i].flags|=SHF_EXECINSTR;
    *result=out; out=(OcObject){0}; rc=0;
done: oc_free(&out); free(names.p); return rc;
}

int oc_partial(const char *output,const char *const *inputs,size_t n,OcError *e) {
    OcObject out={0};
    int rc=oc_combine(&out,inputs,n,NULL,e);
    if(!rc) rc=oc_elf_write(output,&out,e);
    oc_free(&out); return rc;
}

/* Parsed input cache for repeated links in a compiler process. Compare
 * contents exactly, including when a path is replaced within one clock tick. */
typedef struct { OcBytes bytes; OcObject parsed; } CachedInput;
struct ObjChainSession { CachedInput *inputs; size_t count; };
void objchain_session_destroy(ObjChainSession *s) {
    if(!s) return;
    for(size_t i=0;i<s->count;i++) {
        free(s->inputs[i].bytes.p); oc_free(&s->inputs[i].parsed);
    }
    free(s->inputs); free(s);
}
ObjChainSession *objchain_session_create(size_t count) {
    if(!count || count>OC_MAX/sizeof(CachedInput)) return NULL;
    ObjChainSession *s=calloc(1,sizeof *s);
    if(s && !(s->inputs=calloc(count,sizeof *s->inputs))) { free(s); return NULL; }
    if(s) s->count=count;
    return s;
}
int objchain_session_link(ObjChainSession *s,const char *const *paths,size_t count,
                          const char *entry,const char *output,size_t *reused,ObjChainError *error) {
    OcError e={0}; OcIndex names={0}; OcObject out={0}; int rc=-1;
    if(reused) *reused=0;
    if(!s || !paths || count!=s->count || !output || !*output || !entry || !*entry) {
        oc_error(&e,"invalid incremental link request"); goto done;
    }
    for(size_t i=0;i<count;i++) {
        CachedInput *c=s->inputs+i; OcBytes b={0};
        if(!paths[i]) { oc_error(&e,"missing input"); goto done; }
        if(oc_read(paths[i],&b,&e)) { free(b.p); goto done; }
        if(c->bytes.n && b.n==c->bytes.n && !memcmp(b.p,c->bytes.p,b.n)) {
            free(b.p); if(reused) ++*reused;
        } else {
            OcObject parsed={0};
            if(oc_elf_read_bytes(paths[i],&b,&parsed,&e)) { free(b.p); goto done; }
            free(c->bytes.p); oc_free(&c->parsed); c->bytes=b; c->parsed=parsed;
        }
        if(!i) { out.machine=c->parsed.machine; out.elf_flags=c->parsed.elf_flags; }
        if(out.machine!=c->parsed.machine || out.elf_flags!=c->parsed.elf_flags) {
            oc_error(&e,"incompatible incremental inputs"); goto done;
        }
        if(oc_transfer_object(&out,&names,&c->parsed,&e)) goto done;
    }
    rc=oc_static_object(output,entry,&out,&e);
done:
    if(error) snprintf(error->message,sizeof error->message,"%s",e.text);
    free(names.p); oc_free(&out); return rc;
}
