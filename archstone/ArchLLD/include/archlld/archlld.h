#ifndef ARCHLLD_H
#define ARCHLLD_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define ARCHLLD_ABI_VERSION 1u
/* Contexts are independently owned, single-thread-affine. Errors borrowed until
   next operation. Results are immutable owning handles, even after context free. */
typedef struct archlld_context archlld_context;
typedef struct archlld_result archlld_result;
typedef struct archlld_library archlld_library;
typedef struct archlld_session archlld_session;
typedef struct archlld_space archlld_space;
typedef struct archlld_plan archlld_plan;
typedef struct archlld_lease archlld_lease;
/* Returns 0 and a guest virtual address on success; nonzero unresolved.
   Ordinal imports are represented as "#123". Callback may not reenter context. */
typedef int (*archlld_guest_resolver)(void *user,const char *module,const char *symbol,uint64_t *address);
typedef struct archlld_input {
    const char *name;
    const uint8_t *data;
    size_t size;
} archlld_input;
/* Compiler-owned LTO/binary transformation. Borrowed preliminary report and
   inputs are valid during callback. Replacement array/buffers must remain
   valid until archlld_transform_link returns; ArchLLD copies before linking.
   Callback may not reenter the same context. */
typedef int (*archlld_transform_fn)(void *user,const archlld_input *,size_t,
                                   const char *report,const archlld_input **replacement,size_t *count);
typedef struct archlld_options {
    uint32_t abi_version;
    const char *entry;
    uint64_t base;
    int collect;
    int relocatable;
    int proof_required;
} archlld_options;
uint32_t archlld_abi_version(void);
archlld_options archlld_default_options(void);
archlld_context *archlld_open(const char *format_directory);
void archlld_close(archlld_context *);
const char *archlld_error(const archlld_context *);
void archlld_result_free(archlld_result *);
const uint8_t *archlld_result_bytes(const archlld_result *,size_t *);
const char *archlld_result_report(const archlld_result *);
const char *archlld_result_proofs(const archlld_result *);
const char *archlld_result_dot(const archlld_result *);
const uint8_t *archlld_result_gbin(const archlld_result *,size_t *);
int archlld_inspect(archlld_context *,const archlld_input *,const char *format,archlld_result **);
int archlld_link(archlld_context *,const archlld_input *,size_t,const archlld_options *,archlld_result **);
/* Native provider mode: 0 partial, 1 shared, 2 PIE; structural only. */
int archlld_native_available(void);
int archlld_native_link(archlld_context *,const archlld_input *,size_t,int mode,const char *entry,const char *const *needed,size_t needed_count,archlld_result **);
int archlld_transform_link(archlld_context *,const archlld_input *,size_t,const archlld_options *,archlld_transform_fn,void *,archlld_result **);
int archlld_policy_link(archlld_context *,const archlld_input *,size_t,const archlld_options *,const char *language,const char *script,archlld_result **);
int archlld_verify(archlld_context *,const archlld_input *,const char *proof);
int archlld_virtual_load(archlld_context *,const archlld_input *,const char *format,uint64_t requested_base,archlld_result **);
/* Durable loading namespace (no guest execution). Plans are generation-bound;
   leases prevent unmapping while a caller is using a module. */
archlld_space *archlld_space_new(void);
void archlld_space_free(archlld_space *);
void archlld_plan_free(archlld_plan *);
void archlld_lease_free(archlld_lease *);
uint64_t archlld_space_version(const archlld_space *);
int archlld_space_plan(archlld_context *,archlld_space *,const archlld_input *,const char *format,
                       uint64_t base,archlld_plan **);
int archlld_space_prepare_pe(archlld_context *,archlld_space *,const archlld_input *,const char *format,
                             uint64_t base,archlld_guest_resolver,void *user,archlld_plan **);
int archlld_space_commit(archlld_context *,archlld_space *,const archlld_plan *);
int archlld_space_commit_batch(archlld_context *,archlld_space *,const archlld_plan *const *,size_t);
int archlld_space_lease(archlld_context *,archlld_space *,const char *name,archlld_lease **);
int archlld_space_unload(archlld_context *,archlld_space *,const char *name);
int archlld_lease_read(archlld_context *,const archlld_lease *,uint64_t address,size_t count,archlld_result **);
/* System loader calls native constructors per operating system rules; addresses
   returned by system_symbol become invalid after system_close. */
int archlld_system_open(archlld_context *,const char *path,archlld_library **);
int archlld_system_symbol(archlld_context *,archlld_library *,const char *name,void **);
void archlld_system_close(archlld_library *);
/* Stored artifacts are exact, content-addressed. A session link may reuse complete
   verified images only if every input and policy fingerprint matches. */
int archlld_session_open(archlld_context *,const char *directory,archlld_session **);
void archlld_session_close(archlld_session *);
int archlld_session_link(archlld_context *,archlld_session *,const char *name,
                    const archlld_input *,size_t,const archlld_options *,archlld_result **);
int archlld_session_fork(archlld_context *,archlld_session *,const char *name,uint64_t revision);
int archlld_session_restore(archlld_context *,archlld_session *,const char *name,uint64_t expected,uint64_t revision);
int archlld_session_compare(archlld_context *,archlld_session *,uint64_t left,uint64_t right,archlld_result **);
int archlld_session_history(archlld_context *,archlld_session *,const char *name,archlld_result **);
#ifdef __cplusplus
}
#endif
#endif
