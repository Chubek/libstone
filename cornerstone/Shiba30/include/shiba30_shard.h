#ifndef SHIBA30_SHARD_H
#define SHIBA30_SHARD_H

#include "shiba30.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SH_SHARD_ABI_VERSION 1u
#define SH_SHARD_SYMBOL "shiba30_shard_v1"

/* Host operations for a shard pass. They have the same contracts as the
 * corresponding sh_* functions. The context is borrowed during the pass. */
typedef struct {
    uint32_t version;
    size_t size;
    int (*fail)(sh_context *, const char *);
    const char *(*source)(const sh_context *, size_t *);
    int (*location)(const sh_context *, size_t, const char **, size_t *);
    size_t (*pragma_count)(const sh_context *);
    int (*pragma_at)(const sh_context *, size_t, sh_pragma *);
    size_t (*count)(const sh_context *, sh_tree);
    sh_id (*root)(const sh_context *, sh_tree);
    int (*get)(const sh_context *, sh_tree, sh_id, sh_node *);
    int (*walk)(const sh_context *, sh_tree, sh_visit, void *);
    sh_id (*add)(sh_context *, sh_tree, const sh_node *);
    int (*set_root)(sh_context *, sh_tree, sh_id);
    int (*rewrite)(sh_context *, sh_id, const char *, const char *);
    int (*replace)(sh_context *, sh_id, const sh_node *);
    int (*clear_ir)(sh_context *);
    sh_id (*emit)(sh_context *, const sh_instruction *);
    int (*connect)(sh_context *, const sh_edge *);
    size_t (*instruction_count)(const sh_context *);
    int (*instruction_at)(const sh_context *, sh_id, sh_instruction *);
    size_t (*edge_count)(const sh_context *);
    int (*edge_at)(const sh_context *, size_t, sh_edge *);
    int (*reachable)(const sh_context *, sh_id, sh_id);
} sh_shard_host_v1;

typedef int (*sh_shard_run_v1)(sh_context *, const sh_shard_host_v1 *);
typedef struct {
    sh_phase phase;
    sh_shard_run_v1 run;
} sh_shard_pass_v1;

typedef struct {
    uint32_t version;
    size_t size; /* sizeof(sh_shard_dispatch_v1) */
    const char *name; /* nonempty and unique within a context */
    const sh_shard_pass_v1 *passes;
    size_t pass_count;
} sh_shard_dispatch_v1;

/* Export this entry point from a trusted native library. Return an immutable
 * descriptor and pass array valid until unload. Passes return one on success
 * or zero on failure; call host->fail to supply a diagnostic. Do not retain
 * the context or let exceptions cross either ABI boundary. */
typedef const sh_shard_dispatch_v1 *(*sh_shard_entry_v1)(void);
const sh_shard_dispatch_v1 *shiba30_shard_v1(void);

/* Open and register a shard atomically. Passes run in registration order
 * within their phase, alongside native passes registered by sh_add_pass.
 * The library remains loaded until the context is freed. On failure, returns
 * zero and sets sh_error; no passes from that load are installed. */
int sh_load_shard(sh_context *, const char *path);

#ifdef __cplusplus
}
#endif
#endif
