#ifndef SHIBA30_POLICY_H
#define SHIBA30_POLICY_H
#include "shiba30.h"
#ifdef __cplusplus
extern "C" {
#endif

#define SH_POLICY_VERSION 1u
enum {
    SH_ALLOW_SCRIPTS  = 1u << 0,
    SH_ALLOW_NATIVE   = 1u << 1,
    SH_ALLOW_EXTERNAL = 1u << 2,
    SH_ALLOW_IMPORTS  = 1u << 3,
    SH_POLICY_ALL     = 15u
};
typedef struct {
    uint32_t version;
    size_t size;
    uint32_t permissions;
    size_t input_bytes, tree_nodes, output_bytes;
} sh_policy;
/* Defaults preserve trusted historical embedding behavior. Restricted
 * disables all four optional authorities. Neither is an OS sandbox. */
sh_policy sh_default_policy(void);
sh_policy sh_restricted_policy(void);
/* Set on an idle context before provider installation. Policy changes may
 * only narrow permissions and ceilings; use a fresh context to restore them.
 * Limits bound both AST and CST separately, source snapshots, callback
 * output, and serialized output. Callbacks themselves remain trusted code. */
int sh_set_policy(sh_context *, const sh_policy *);
int sh_get_policy(const sh_context *, sh_policy *);
int sh_policy_allows(const sh_context *, uint32_t permissions);

#ifdef __cplusplus
}
#endif
#endif
