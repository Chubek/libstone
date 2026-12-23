#ifndef OBJCHAIN_SDK_H
#define OBJCHAIN_SDK_H
#include "objchain_api.h"
#include <elf.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ELF constants from elf.h are used for types, bindings, flags and machines.
 * Section and symbol IDs are zero-based, stable until object destruction. */
#define OBJCHAIN_UNDEFINED UINT32_MAX
#define OBJCHAIN_ABSOLUTE (UINT32_MAX-1u)
#define OBJCHAIN_COMMON (UINT32_MAX-2u)
typedef struct ObjChainObject ObjChainObject;
typedef struct ObjChainImage ObjChainImage;
typedef struct ObjChainArchive ObjChainArchive;
typedef struct {
    uint64_t image_base; /* zero selects the native default */
    unsigned gc_sections; /* root at entry, named roots and SHF_GNU_RETAIN */
    const char *const *roots;
    size_t root_count;
} ObjChainStaticOptions;
typedef struct {
    const char *name;
    uint16_t machine;
    unsigned bits;
    int native_final_link;
} ObjChainTarget;
typedef struct {
    const char *name;
    uint32_t type;
    uint64_t flags, alignment, size, entry_size;
    const unsigned char *data; /* Borrowed, invalidated by mutation. */
} ObjChainSectionInfo;
typedef struct {
    const char *name;
    uint32_t section;
    uint64_t value, size;
    unsigned char info, visibility;
} ObjChainSymbolInfo;
typedef struct {
    uint32_t section, symbol, type;
    uint64_t offset;
    int64_t addend;
} ObjChainRelocationInfo;

size_t objchain_target_count(void);
int objchain_target_at(size_t index, ObjChainTarget *target);
int objchain_target_find(const char *name, ObjChainTarget *target);
int objchain_target_relocation(uint16_t machine, const char *name, uint32_t *type);
int objchain_target_relocation_width(uint16_t machine, uint32_t type);

ObjChainObject *objchain_object_create(uint16_t machine, uint32_t flags, ObjChainError *);
ObjChainObject *objchain_object_read(const char *path, ObjChainError *);
ObjChainObject *objchain_object_combine(const char *const *inputs, size_t count, ObjChainError *);
void objchain_object_destroy(ObjChainObject *);
int objchain_object_target(const ObjChainObject *, ObjChainTarget *, uint32_t *flags);
size_t objchain_section_count(const ObjChainObject *);
size_t objchain_symbol_count(const ObjChainObject *);
size_t objchain_relocation_count(const ObjChainObject *);
int objchain_section_get(const ObjChainObject *, uint32_t, ObjChainSectionInfo *);
int objchain_symbol_get(const ObjChainObject *, uint32_t, ObjChainSymbolInfo *);
int objchain_relocation_get(const ObjChainObject *, uint32_t, ObjChainRelocationInfo *);
int objchain_section_create(ObjChainObject *, const char *, uint32_t type,
                            uint64_t flags, uint64_t alignment, uint32_t *id, ObjChainError *);
int objchain_section_append(ObjChainObject *, uint32_t, const void *, size_t, ObjChainError *);
int objchain_symbol_define(ObjChainObject *, const ObjChainSymbolInfo *, uint32_t *id, ObjChainError *);
int objchain_relocation_add(ObjChainObject *, const ObjChainRelocationInfo *, ObjChainError *);
int objchain_debug_location(ObjChainObject *, uint32_t section, uint64_t offset,
                           const char *file, uint32_t line, uint32_t column, ObjChainError *);
int objchain_debug_finish(ObjChainObject *, ObjChainError *);
int objchain_object_validate(const ObjChainObject *, ObjChainError *);
int objchain_object_write(const ObjChainObject *, const char *, ObjChainError *);
int objchain_object_link_static(const ObjChainObject *, const char *entry, const char *output,
                                 ObjChainError *);

int objchain_object_link_static_ex(const ObjChainObject *, const char *entry, const char *output,
                                   const ObjChainStaticOptions *, ObjChainError *);
int objchain_link_static_ex(const char *output, const char *entry, const char *const *inputs,
                            size_t count, const ObjChainStaticOptions *, ObjChainError *);

/* Indexed GNU archive reader. Returned names/data are borrowed until close. */
ObjChainArchive *objchain_archive_open(const char *path, ObjChainError *);
void objchain_archive_close(ObjChainArchive *);
size_t objchain_archive_member_count(const ObjChainArchive *);
size_t objchain_archive_symbol_count(const ObjChainArchive *);
int objchain_archive_symbol(const ObjChainArchive *, size_t index, const char **name, size_t *member);
int objchain_archive_member_data(const ObjChainArchive *, size_t index, const unsigned char **data, size_t *size);
ObjChainObject *objchain_archive_member_object(const ObjChainArchive *, size_t index, ObjChainError *);

/* Fixed input slots, ELF64 objects only. Destroy releases all cached data. */
typedef struct ObjChainSession ObjChainSession;
ObjChainSession *objchain_session_create(size_t count);
void objchain_session_destroy(ObjChainSession *);
int objchain_session_link(ObjChainSession *,const char *const *paths,size_t count,
                          const char *entry,const char *output,size_t *reused,ObjChainError *);

/* Native AMD64 JIT for trusted, already combined freestanding objects.
 * No external imports, TLS, GOT or constructors. Images own their storage;
 * pointers returned by lookup expire when the image is destroyed. */
ObjChainImage *objchain_jit_load(const ObjChainObject *, ObjChainError *);
void *objchain_jit_lookup(const ObjChainImage *, const char *name);
void objchain_jit_destroy(ObjChainImage *);

#ifdef __cplusplus
}
#endif
#endif
