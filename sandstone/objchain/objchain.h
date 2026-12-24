#ifndef OBJCHAIN_H
#define OBJCHAIN_H
#include <elf.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "stdspec.h"
#include "objchain_sdk.h"
#define OC_MAX (64u * 1024u * 1024u)
#define OC_UNDEF UINT32_MAX
#define OC_ABS (UINT32_MAX - 1u)
#define OC_COMMON (UINT32_MAX - 2u)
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
    uint16_t machine;
    uint32_t elf_flags;
} OcObject;
typedef struct { const char *name; uint32_t value; } OcEntry;
typedef struct { OcEntry *p; size_t n,cap; } OcIndex;

typedef struct {
    uint32_t section,file,line,column;
    uint64_t offset;
    size_t order;
} OcDwarfLocation;
typedef struct {
    OcDwarfLocation *locations;
    size_t location_count,location_capacity;
    char **files;
    size_t file_count,file_capacity,file_bytes;
    OcIndex file_index;
} OcDwarfBuilder;

typedef enum { OC_PLAN_RELOCATABLE = 1, OC_PLAN_STATIC } OcPlanMode;
typedef struct { char *name; int library; } OcPlanInput;
typedef struct {
    const char *path;
    char *entry;
    OcPlanInput *inputs;
    char **search_dirs;
    size_t input_count, input_capacity, dir_count, dir_capacity;
    OcPlanMode mode;
} OcLinkPlan;

typedef struct {
    const char *name;
    size_t member;
} OcArchiveSymbol;
typedef struct {
    OcBytes bytes;
    OcArchiveSymbol *symbols;
    size_t symbol_count;
    size_t *members;
    size_t member_count, member_capacity;
} OcArchive;

#ifdef __cplusplus
extern "C" {
#endif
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
/* Accumulate locations while building code. Emit once into the object before
 * serialization; emission failure leaves its original sections intact. */
int oc_dwarf_loc(OcDwarfBuilder *,const OcObject *,uint32_t,uint64_t,
                 const char *,uint32_t,uint32_t,OcError *);
int oc_dwarf_emit(OcDwarfBuilder *,OcObject *,OcError *);
void oc_dwarf_free(OcDwarfBuilder *);
int oc_width(uint32_t);
int oc_fix_target(uint16_t,unsigned char *,size_t,uint32_t,uint64_t,int64_t,uint64_t,OcError *);
int oc_fix(unsigned char *,size_t,uint32_t,uint64_t,int64_t,uint64_t,OcError *);
int oc_elf_read(const char *,OcObject *,OcError *);
int oc_elf_read_bytes(const char *,const OcBytes *,OcObject *,OcError *);
int oc_elf_require_export(const char *,const char *,OcError *);
int oc_elf_write(const char *,const OcObject *,OcError *);
int oc_dump(FILE *,const OcObject *);
int oc_sexp_write(FILE *,const OcObject *);
int oc_sexp_read(const char *,OcObject *,OcError *);
int oc_spec_read(const char *,OcObject *,OcError *);
int oc_link_spec(const char *,const char *,OcError *);
int oc_link_script(const char *,const char *,OcError *);
char *oc_plan_path(const char *,const char *,OcError *);
int oc_plan_mode(OcLinkPlan *,const char *,OcError *);
int oc_plan_entry(OcLinkPlan *,const char *,OcError *);
int oc_plan_input(OcLinkPlan *,const char *,int,OcError *);
int oc_plan_search(OcLinkPlan *,const char *,OcError *);
int oc_plan_link(const OcLinkPlan *,const char *,OcError *);
void oc_plan_free(OcLinkPlan *);
int oc_archive_open(OcArchive *,const OcBytes *,const char *,OcError *);
int oc_archive_member(const OcArchive *,size_t,OcBytes *);
void oc_archive_free(OcArchive *);
/* Preserve input section contributions while merging a checked, compatible
 * object into an existing link and updating its global symbol index. */
int oc_transfer_object(OcObject *,OcIndex *,const OcObject *,OcError *);
int oc_combine(OcObject *,const char *const *,size_t,const char *,OcError *);
int oc_static_object_ex(const char *,const char *,const OcObject *,const ObjChainStaticOptions *,OcError *);
int oc_static_object(const char *,const char *,const OcObject *,OcError *);
int oc_text_object(const char *,const char *,const char *,const char *,OcError *);
int oc_dynamic(const char *,const char *,int,char **,OcError *);
int oc_static(const char *,const char *,const char *const *,size_t,OcError *);
int oc_write_mode(const char *,const void *,size_t,unsigned,OcError *);
int oc_partial(const char *,const char *const *,size_t,OcError *);
int oc_host_link(const char *,char *const *,OcError *);
#ifdef __cplusplus
}
#endif
#endif
