#ifndef OBJCHAIN_H
#define OBJCHAIN_H
#include <elf.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#define OC_MAX (64u * 1024u * 1024u)
#define OC_UNDEF UINT32_MAX
#define OC_ABS (UINT32_MAX - 1u)
typedef struct { char text[256]; } OcError;
typedef struct { unsigned char *p; size_t n, cap; } OcBytes;
typedef struct { char *name; uint32_t type; uint64_t flags, align, size, entsize; OcBytes b; } OcSection;
typedef struct { char *name; uint32_t section; uint64_t value,size; unsigned char info,vis; } OcSymbol;
typedef struct { uint32_t section,symbol,type; uint64_t offset; int64_t addend; } OcReloc;
typedef struct {
    OcSection *sec; size_t ns,cs;
    OcSymbol *sym; size_t ny,cy;
    OcReloc *rel; size_t nr,cr;
    size_t contents_total, name_total;
} OcObject;
typedef struct { const char *name; uint32_t value; } OcEntry;
typedef struct { OcEntry *p; size_t n,cap; } OcIndex;
int oc_find(const OcIndex *,const char *,uint32_t *);
int oc_index(OcIndex *,const char *,uint32_t,OcError *);
int oc_error(OcError *,const char *,...);
void *oc_reserve(void *,size_t *,size_t,size_t,OcError *);
int oc_add(OcBytes *,const void *,size_t,OcError *);
int oc_pad(OcBytes *,uint64_t,OcError *);
int oc_read(const char *,OcBytes *,OcError *);
int oc_write(const char *,const void *,size_t,OcError *);
int oc_range(uint64_t,uint64_t,uint64_t);
int oc_alignment(uint64_t);
char *oc_string(const char *,OcError *);
int oc_u64(const char *,uint64_t *);
int oc_i64(const char *,int64_t *);
int oc_hex(const char *,OcBytes *,OcError *);
void oc_free(OcObject *);
int oc_section(OcObject *,const char *,uint32_t,uint64_t,uint64_t,uint32_t *,OcError *);
int oc_contents(OcObject *,uint32_t,const void *,size_t,OcError *);
int oc_symbol(OcObject *,OcSymbol,uint32_t *,OcError *);
int oc_reloc(OcObject *,OcReloc,OcError *);
int oc_check(const OcObject *,OcError *);
int oc_width(uint32_t);
int oc_fix(unsigned char *,size_t,uint32_t,uint64_t,int64_t,uint64_t,OcError *);
const char *oc_reloc_name(uint32_t);
int oc_elf_read(const char *,OcObject *,OcError *);
int oc_elf_write(const char *,const OcObject *,OcError *);
int oc_dump(FILE *,const OcObject *);
int oc_sexp_write(FILE *,const OcObject *);
int oc_sexp_read(const char *,OcObject *,OcError *);
int oc_spec_read(const char *,OcObject *,OcError *);
int oc_link_spec(const char *,const char *,OcError *);
char *oc_plan_path(const char *,const char *,OcError *);
int oc_combine(OcObject *,const char *const *,size_t,OcError *);
int oc_static(const char *,const char *,const char *const *,size_t,OcError *);
int oc_write_mode(const char *,const void *,size_t,unsigned,OcError *);
int oc_partial(const char *,const char *const *,size_t,OcError *);
int oc_host_link(const char *,char *const *,OcError *);
#endif
