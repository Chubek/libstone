#include "internal.hpp"
#include "shiba30_policy.h"

sh_policy sh_default_policy(void) {
    return {SH_POLICY_VERSION, sizeof(sh_policy), SH_POLICY_ALL,
            64u << 20, 2000000u, 64u << 20};
}
sh_policy sh_restricted_policy(void) {
    auto p = sh_default_policy();
    p.permissions = 0;
    return p;
}
int sh_set_policy(sh_context *c, const sh_policy *p) {
    return c && c->protect([&]{
        require(!c->running && !c->diagnostics.notifying(), "policy configuration locked");
        c->error.clear();
        require(p && p->version == SH_POLICY_VERSION && p->size >= sizeof(sh_policy),
                "incompatible provider trust policy");
        require((p->permissions & ~c->policy.permissions) == 0 &&
                p->input_bytes && p->input_bytes <= c->policy.input_bytes &&
                p->tree_nodes && p->tree_nodes <= c->policy.tree_nodes &&
                p->output_bytes && p->output_bytes <= c->policy.output_bytes,
                "policy must narrow permissions and positive limits");
        c->policy = *p;
        // Report the size of the accepted structure, not the caller's possibly
        // larger forward-compatible tail.
        c->policy.size = sizeof(sh_policy);
        for (auto& tree : c->trees) tree.max_nodes = p->tree_nodes;
    });
}
int sh_get_policy(const sh_context *c, sh_policy *p) {
    if (!c || !p) return 0;
    *p = c->policy;
    return 1;
}
int sh_policy_allows(const sh_context *c, uint32_t permissions) {
    return c && !(permissions & ~SH_POLICY_ALL) &&
           (c->policy.permissions & permissions) == permissions;
}
