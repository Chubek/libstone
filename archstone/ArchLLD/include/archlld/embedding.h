#ifndef ARCHLLD_EMBEDDING_H
#define ARCHLLD_EMBEDDING_H
#include <archlld/archlld.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Additive embedding ABI; existing archlld.h ABI v1 stays intact. */
#define ARCHLLD_EMBED_ABI_VERSION 1u
typedef struct archlld_prepared_image archlld_prepared_image;
typedef struct archlld_plan_group archlld_plan_group;
enum {
    ARCHLLD_CAP_ELF_PREPARE=1u<<0, ARCHLLD_CAP_PE_PREPARE=1u<<1,
    ARCHLLD_CAP_MACHO_PREPARE=1u<<2, ARCHLLD_CAP_HOST_MAPPING=1u<<3,
    ARCHLLD_CAP_DWARF=1u<<4, ARCHLLD_CAP_IPC=1u<<5,
    ARCHLLD_CAP_SESSIONS=1u<<6, ARCHLLD_CAP_PROOF=1u<<7,
    ARCHLLD_CAP_NATIVE_PROVIDER=1u<<8
};
enum { ARCHLLD_IMAGE_INSPECT=0, ARCHLLD_IMAGE_PREPARE=1 };
enum { ARCHLLD_PERM_READ=1, ARCHLLD_PERM_WRITE=2, ARCHLLD_PERM_EXECUTE=4 };
enum {
    ARCHLLD_LIFECYCLE_TLS_CALLBACK=1, ARCHLLD_LIFECYCLE_ENTRY=2,
    ARCHLLD_LIFECYCLE_INIT=3, ARCHLLD_LIFECYCLE_FINI=4
};
enum { ARCHLLD_EXPORT_ABSOLUTE=1, ARCHLLD_EXPORT_FORWARDER=2, ARCHLLD_EXPORT_ORDINAL=4 };
typedef struct archlld_alignment {const char *section;uint64_t alignment;} archlld_alignment;
typedef struct archlld_link_config {
    uint32_t abi_version,struct_size;
    archlld_options core;
    int preserve_debug;
    const archlld_alignment *alignments;
    size_t alignment_count;
    const char *const *retain;
    size_t retain_count;
    const char *const *order;
    size_t order_count;
} archlld_link_config;
archlld_link_config archlld_default_link_config(void);
int archlld_link_ex(archlld_context *,const archlld_input *,size_t,const archlld_link_config *,archlld_result **);
int archlld_session_link_ex(archlld_context *,archlld_session *,const char *,const archlld_input *,size_t,const archlld_link_config *,archlld_result **);
typedef struct archlld_prepare_options {
    uint32_t abi_version,struct_size;
    const char *format;  /* NULL or empty: ArchBFO detection */
    uint64_t base;
    int use_preferred_base; /* permits an explicit address of zero when false */
    int mode;
    int has_pe_tls_index;
    uint32_t pe_tls_index;
    int proof_required;
} archlld_prepare_options;
typedef struct archlld_image_info {
    const char *name,*format;
    uint64_t base,entry;
    size_t regions,imports,bindings,exports,lifecycle,fixups,layout_proofs;
    int prepared,has_tls,fixed_base,proof_checked;
} archlld_image_info;
typedef struct archlld_region_view {
    uint64_t address,size;
    uint32_t permissions;
    const uint8_t *initialized;
    size_t initialized_size;
} archlld_region_view;
typedef struct archlld_binding_view {
    const char *module,*symbol;
    uint64_t slot,address;
    uint32_t ordinal;
    int has_ordinal,delayed;
} archlld_binding_view;
typedef struct archlld_export_view {
    const char *name,*forwarder;
    uint64_t address;
    uint32_t ordinal,flags;
} archlld_export_view;
typedef struct archlld_tls_view {
    const uint8_t *initialized;
    size_t initialized_size;
    uint64_t zero_fill,alignment,index_address;
    uint32_t index;
    int has_index;
} archlld_tls_view;
typedef struct archlld_lifecycle_view {uint32_t kind;uint64_t address;} archlld_lifecycle_view;
typedef struct archlld_fixup_view {
    const char *kind,*certificate;
    uint64_t address,symbol,encoded;
    int64_t addend;
    uint32_t bits;
    int pc_relative,is_signed;
} archlld_fixup_view;
typedef struct archlld_layout_proof_view {
    uint64_t start,size,end,alignment,prior_end;
    const char *certificate;
} archlld_layout_proof_view;
uint32_t archlld_embedding_abi_version(void);
uint64_t archlld_capabilities(void);
archlld_prepare_options archlld_default_prepare_options(void);
/* No native execution is performed. Resolver and all callbacks are trusted
   application code and may not reenter this context. */
int archlld_prepare_image(archlld_context *,const archlld_input *,const archlld_prepare_options *,
                          archlld_guest_resolver,void *,archlld_prepared_image **);
void archlld_prepared_image_free(archlld_prepared_image *);
int archlld_prepared_image_info(const archlld_prepared_image *,archlld_image_info *);
int archlld_prepared_image_region(const archlld_prepared_image *,size_t,archlld_region_view *);
const char *archlld_prepared_image_import(const archlld_prepared_image *,size_t);
int archlld_prepared_image_binding(const archlld_prepared_image *,size_t,archlld_binding_view *);
int archlld_prepared_image_export(const archlld_prepared_image *,size_t,archlld_export_view *);
int archlld_prepared_image_tls(const archlld_prepared_image *,archlld_tls_view *);
int archlld_prepared_image_lifecycle(const archlld_prepared_image *,size_t,archlld_lifecycle_view *);
int archlld_prepared_image_fixup(const archlld_prepared_image *,size_t,archlld_fixup_view *);
int archlld_prepared_image_layout_proof(const archlld_prepared_image *,size_t,archlld_layout_proof_view *);
int archlld_prepared_image_verify(archlld_context *,const archlld_prepared_image *);
/* Allocate an initialized TLS template copy with zero-filled tail. The
   embedding runtime owns thread allocation, required alignment and ABI setup. */
int archlld_prepared_image_tls_block(archlld_context *,const archlld_prepared_image *,archlld_result **);
/* Plan publication to an ArchLLD virtual namespace; no host map is implied.
   Inspection-only images remain unbound and unrelocated when published.
   If preparation generated proofs, planning replays them before publication. */
int archlld_prepared_image_plan(archlld_context *,archlld_space *,const archlld_prepared_image *,
                              const char *name,archlld_plan **);
/* Atomic guest namespace replacement requires an existing module with no
   active leases, and the same generation at commit. Runtime quiescence/state
   migration beyond the lease discipline remains the embedding host's job. */
int archlld_prepared_image_replace_plan(archlld_context *,archlld_space *,const archlld_prepared_image *,
                                       const char *name,archlld_plan **);
/* Demand-driven PE module provider. Module names are canonical ASCII
   lowercase. Output bytes are borrowed until the next provider call or until
   prepare_pe_group returns, whichever occurs first; the engine copies them.
   No implicit filesystem search or native execution. */
typedef struct archlld_module_source {
    archlld_input input;
    const char *format;
    uint64_t base;
    int has_tls_index;
    uint32_t tls_index;
} archlld_module_source;
typedef int (*archlld_module_provider)(void *,const char *canonical_name,archlld_module_source *);
int archlld_prepare_pe_group(archlld_context *,archlld_space *,const char *root,
                            archlld_module_provider,void *,archlld_guest_resolver,void *,
                            archlld_plan_group **);
void archlld_plan_group_free(archlld_plan_group *);
size_t archlld_plan_group_size(const archlld_plan_group *);
const char *archlld_plan_group_name(const archlld_plan_group *,size_t);
int archlld_plan_group_image(archlld_context *,const archlld_plan_group *,size_t,archlld_prepared_image **);
int archlld_plan_group_commit(archlld_context *,archlld_space *,const archlld_plan_group *);
/* Extensible guest address-space provider. Callbacks return zero for success.
   Begin must leave no state on failure. After successful begin, any failed
   reserve/write/zero/protect/commit causes exactly one abort.
   The provider owns any transactional memory, including rollback semantics.
   reserve creates non-executable inaccessible/initializable staging storage.
   protect receives final guest permissions. No W+X or entry execution.
   A provider must atomically publish on commit, or leave staging abortable. */
typedef struct archlld_memory_provider {
    uint32_t abi_version,struct_size;
    void *user;
    int (*begin)(void *,const archlld_image_info *);
    int (*reserve)(void *,uint64_t address,uint64_t size);
    int (*write)(void *,uint64_t address,const uint8_t *,size_t);
    int (*zero)(void *,uint64_t address,uint64_t size);
    int (*protect)(void *,uint64_t address,uint64_t size,uint32_t permissions);
    int (*commit)(void *);
    void (*abort)(void *);
} archlld_memory_provider;
int archlld_prepared_image_materialize(archlld_context *,const archlld_prepared_image *,
                                       const archlld_memory_provider *);
/* Debug lookup uses link-time virtual addresses; add/remove runtime load bias
   externally. Source paths are metadata and are never opened by the engine. */
int archlld_debug_report(archlld_context *,const archlld_input *,archlld_result **);
int archlld_debug_source(archlld_context *,const archlld_input *,uint64_t address,archlld_result **);
/* Stable discovery table for applications which load libarchlld dynamically.
   All entries are library-owned and remain valid while the library is loaded. */
typedef struct archlld_embedding_api {
    uint32_t abi_version,struct_size;
    uint64_t (*capabilities)(void);
    archlld_context *(*open)(const char *);
    void (*close)(archlld_context *);
    const char *(*error)(const archlld_context *);
    int (*prepare)(archlld_context *,const archlld_input *,const archlld_prepare_options *,
                   archlld_guest_resolver,void *,archlld_prepared_image **);
    void (*free_image)(archlld_prepared_image *);
    int (*image_info)(const archlld_prepared_image *,archlld_image_info *);
    int (*region)(const archlld_prepared_image *,size_t,archlld_region_view *);
    int (*materialize)(archlld_context *,const archlld_prepared_image *,const archlld_memory_provider *);
    int (*link)(archlld_context *,const archlld_input *,size_t,const archlld_options *,archlld_result **);
    int (*inspect)(archlld_context *,const archlld_input *,const char *,archlld_result **);
    void (*free_result)(archlld_result *);
    int (*debug_source)(archlld_context *,const archlld_input *,uint64_t,archlld_result **);
} archlld_embedding_api;
const archlld_embedding_api *archlld_get_embedding_api(uint32_t abi_version);
#ifdef __cplusplus
}
#endif
#endif
