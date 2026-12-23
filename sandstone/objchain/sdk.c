#include "sdk_internal.h"
#include <stdlib.h>
#include <string.h>

int oc_sdk_result(int rc, const OcError *e, ObjChainError *error) {
    if(error) snprintf(error->message,sizeof error->message,"%s",
                       rc ? (e->text[0]?e->text:"operation failed") : "");
    return rc ? -1 : 0;
}
static const ObjChainTarget targets[] = {
    {"elf64-x86-64", EM_X86_64, 64, 1},
    {"elf64-aarch64", EM_AARCH64, 64, 1},
    {"elf64-riscv64", EM_RISCV, 64, 1}
};
size_t objchain_target_count(void) { return sizeof targets / sizeof *targets; }
int objchain_target_at(size_t i, ObjChainTarget *t) {
    if(!t || i>=objchain_target_count()) return -1;
    *t=targets[i]; return 0;
}
int objchain_target_find(const char *name, ObjChainTarget *t) {
    if(name && t) for(size_t i=0;i<objchain_target_count();++i)
        if(!strcmp(name,targets[i].name)) return objchain_target_at(i,t);
    return -1;
}
int objchain_target_relocation(uint16_t m,const char *name,uint32_t *t) {
    return oc_target_reloc_code(m,name,t);
}
int objchain_target_relocation_width(uint16_t m,uint32_t t) { return oc_target_width(m,t); }
ObjChainObject *objchain_object_create(uint16_t m,uint32_t f,ObjChainError *error) {
    OcError e={0}; ObjChainObject *o=NULL;
    if(!m || !oc_target_name(m)) oc_error(&e,"unsupported target");
    else if(!(o=calloc(1,sizeof *o))) oc_error(&e,"out of memory");
    else { o->object.machine=m; o->object.elf_flags=f; }
    oc_sdk_result(!o,&e,error); return o;
}
void objchain_object_destroy(ObjChainObject *o) {
    if(o) { oc_free(&o->object); oc_dwarf_free(&o->dwarf); free(o); }
}
ObjChainObject *objchain_object_read(const char *path,ObjChainError *error) {
    OcError e={0}; ObjChainObject *o=calloc(1,sizeof *o);
    if(!o || !path || !*path) oc_error(&e,"object or path unavailable");
    else if(!oc_elf_read(path,&o->object,&e)) {
        oc_sdk_result(0,&e,error); return o;
    }
    objchain_object_destroy(o); oc_sdk_result(-1,&e,error); return NULL;
}
ObjChainObject *objchain_object_combine(const char *const *inputs,size_t n,ObjChainError *error) {
    OcError e={0}; ObjChainObject *o=calloc(1,sizeof *o);
    if(!o || !inputs || !n) { oc_error(&e,"inputs required"); goto failed; }
    for(size_t i=0;i<n;++i) if(!inputs[i] || !*inputs[i]) {
        oc_error(&e,"invalid input path"); goto failed;
    }
    if(!oc_combine(&o->object,inputs,n,NULL,&e)) { oc_sdk_result(0,&e,error); return o; }
failed:
    objchain_object_destroy(o); oc_sdk_result(-1,&e,error); return NULL;
}
int objchain_object_target(const ObjChainObject *o,ObjChainTarget *t,uint32_t *f) {
    if(!o || !t || objchain_target_find(oc_target_name(o->object.machine),t)) return -1;
    if(f) *f=o->object.elf_flags;
    return 0;
}
size_t objchain_section_count(const ObjChainObject *o) { return o?o->object.ns:0; }
size_t objchain_symbol_count(const ObjChainObject *o) { return o?o->object.ny:0; }
size_t objchain_relocation_count(const ObjChainObject *o) { return o?o->object.nr:0; }
int objchain_section_get(const ObjChainObject *o,uint32_t i,ObjChainSectionInfo *v) {
    if(!o || !v || i>=o->object.ns) return -1;
    const OcSection *s=o->object.sec+i;
    *v=(ObjChainSectionInfo){s->name,s->type,s->flags,s->align,s->size,s->entsize,s->b.p}; return 0;
}
int objchain_symbol_get(const ObjChainObject *o,uint32_t i,ObjChainSymbolInfo *v) {
    if(!o || !v || i>=o->object.ny) return -1;
    const OcSymbol *s=o->object.sym+i;
    *v=(ObjChainSymbolInfo){s->name,s->section,s->value,s->size,s->info,s->vis}; return 0;
}
int objchain_relocation_get(const ObjChainObject *o,uint32_t i,ObjChainRelocationInfo *v) {
    if(!o || !v || i>=o->object.nr) return -1;
    const OcReloc *r=o->object.rel+i;
    *v=(ObjChainRelocationInfo){r->section,r->symbol,r->type,r->offset,r->addend}; return 0;
}
int objchain_section_create(ObjChainObject *o,const char *name,uint32_t type,uint64_t flags,
                            uint64_t align,uint32_t *id,ObjChainError *error) {
    OcError e={0};
    int rc=!o || !id || !oc_target_section(o->object.machine,type) ||
        (flags&(SHF_GROUP|SHF_LINK_ORDER|SHF_INFO_LINK|SHF_COMPRESSED)) ?
        oc_error(&e,"unsupported section or invalid argument"):
        oc_section(&o->object,name,type,flags,align,id,&e);
    return oc_sdk_result(rc,&e,error);
}
int objchain_section_append(ObjChainObject *o,uint32_t id,const void *p,size_t n,ObjChainError *error) {
    OcError e={0};
    int rc=o?oc_contents(&o->object,id,p,n,&e):oc_error(&e,"object required");
    return oc_sdk_result(rc,&e,error);
}
int objchain_symbol_define(ObjChainObject *o,const ObjChainSymbolInfo *v,uint32_t *id,ObjChainError *error) {
    OcError e={0};
    int rc=(!o || !v || !id || v->visibility>3)?oc_error(&e,"invalid symbol"):
        oc_symbol(&o->object,(OcSymbol){(char *)v->name,v->section,v->value,v->size,v->info,v->visibility},id,&e);
    return oc_sdk_result(rc,&e,error);
}
int objchain_relocation_add(ObjChainObject *o,const ObjChainRelocationInfo *v,ObjChainError *error) {
    OcError e={0};
    int rc=(!o || !v)?oc_error(&e,"invalid relocation"):
        oc_reloc(&o->object,(OcReloc){v->section,v->symbol,v->type,v->offset,v->addend},&e);
    return oc_sdk_result(rc,&e,error);
}
int objchain_debug_location(ObjChainObject *o,uint32_t section,uint64_t offset,const char *file,
                           uint32_t line,uint32_t col,ObjChainError *error) {
    OcError e={0};
    int rc=(!o || !file)?oc_error(&e,"invalid source location"):
        oc_dwarf_loc(&o->dwarf,&o->object,section,offset,file,line,col,&e);
    return oc_sdk_result(rc,&e,error);
}
int objchain_debug_finish(ObjChainObject *o,ObjChainError *error) {
    OcError e={0};
    int rc=o?oc_dwarf_emit(&o->dwarf,&o->object,&e):oc_error(&e,"object required");
    if(o && !rc) oc_dwarf_free(&o->dwarf);
    return oc_sdk_result(rc,&e,error);
}
int objchain_object_validate(const ObjChainObject *o,ObjChainError *error) {
    OcError e={0}; return oc_sdk_result(o?oc_check(&o->object,&e):oc_error(&e,"object required"),&e,error);
}
int objchain_object_write(const ObjChainObject *o,const char *path,ObjChainError *error) {
    OcError e={0};
    int rc=(!o || !path || !*path)?oc_error(&e,"object and path required"):oc_elf_write(path,&o->object,&e);
    return oc_sdk_result(rc,&e,error);
}
int objchain_object_link_static(const ObjChainObject *o,const char *entry,const char *path,ObjChainError *error) {
    OcError e={0};
    int rc=(!o || !entry || !*entry || !path || !*path)?oc_error(&e,"object, entry and path required"):
        oc_static_object(path,entry,&o->object,&e);
    return oc_sdk_result(rc,&e,error);
}

int objchain_object_link_static_ex(const ObjChainObject *o,const char *entry,const char *path,
                                   const ObjChainStaticOptions *opt,ObjChainError *error) {
    OcError e={0};
    int rc=(!o || !entry || !*entry || !path || !*path)?oc_error(&e,"object, entry and path required"):
        oc_static_object_ex(path,entry,&o->object,opt,&e);
    return oc_sdk_result(rc,&e,error);
}
int objchain_link_static_ex(const char *path,const char *entry,const char *const *inputs,size_t n,
                            const ObjChainStaticOptions *opt,ObjChainError *error) {
    OcError e={0}; OcObject o={0}; int rc=-1;
    if(!path || !*path || !entry || !*entry || !inputs || !n) {
        oc_error(&e,"inputs, entry and path required"); goto done;
    }
    for(size_t i=0;i<n;++i) if(!inputs[i] || !*inputs[i]) {
        oc_error(&e,"invalid input path"); goto done;
    }
    rc=oc_combine(&o,inputs,n,entry,&e);
    if(!rc) rc=oc_static_object_ex(path,entry,&o,opt,&e);
done: oc_free(&o); return oc_sdk_result(rc,&e,error);
}

struct ObjChainArchive { OcBytes bytes; OcArchive archive; };
void objchain_archive_close(ObjChainArchive *a) {
    if(a) { oc_archive_free(&a->archive); free(a->bytes.p); free(a); }
}
ObjChainArchive *objchain_archive_open(const char *path,ObjChainError *error) {
    OcError e={0}; ObjChainArchive *a=calloc(1,sizeof *a);
    if(!a || !path || !*path) oc_error(&e,"archive or path unavailable");
    else if(!oc_read(path,&a->bytes,&e) && !oc_archive_open(&a->archive,&a->bytes,path,&e)) {
        oc_sdk_result(0,&e,error); return a;
    }
    objchain_archive_close(a); oc_sdk_result(-1,&e,error); return NULL;
}
size_t objchain_archive_member_count(const ObjChainArchive *a) { return a?a->archive.member_count:0; }
size_t objchain_archive_symbol_count(const ObjChainArchive *a) { return a?a->archive.symbol_count:0; }
int objchain_archive_symbol(const ObjChainArchive *a,size_t i,const char **name,size_t *member) {
    if(!a || !name || !member || i>=a->archive.symbol_count) return -1;
    *name=a->archive.symbols[i].name; *member=a->archive.symbols[i].member; return 0;
}
int objchain_archive_member_data(const ObjChainArchive *a,size_t i,const unsigned char **data,size_t *n) {
    OcBytes bytes={0};
    if(!a || !data || !n || oc_archive_member(&a->archive,i,&bytes)) return -1;
    *data=bytes.p; *n=bytes.n; return 0;
}
ObjChainObject *objchain_archive_member_object(const ObjChainArchive *a,size_t i,ObjChainError *error) {
    OcError e={0}; OcBytes bytes={0}; ObjChainObject *o=calloc(1,sizeof *o);
    if(!o || !a || oc_archive_member(&a->archive,i,&bytes)) oc_error(&e,"invalid archive member");
    else if(!oc_elf_read_bytes("archive member",&bytes,&o->object,&e)) {
        oc_sdk_result(0,&e,error); return o;
    }
    objchain_object_destroy(o); oc_sdk_result(-1,&e,error); return NULL;
}
