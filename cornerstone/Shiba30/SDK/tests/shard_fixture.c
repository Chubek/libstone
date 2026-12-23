#include <shiba30_shard.h>
#include <string.h>

static int transform(sh_context *context, const sh_shard_host_v1 *host) {
    size_t size;
    const char *source = host->source(context, &size);
    if (size >= 14 && memcmp(source, "int fail_shard", 14) == 0)
        return host->fail(context, "shard refused input");
    sh_id root = host->root(context, SH_AST);
    sh_node node;
    if (!host->get(context, SH_AST, root, &node)) return 0;
    return host->rewrite(context, root, node.kind, "transformed by shard");
}

static const sh_shard_pass_v1 passes[] = {
    {SH_TRANSFORM, transform},
#ifdef SHIBA30_INVALID_SHARD
    {SH_ADAPT, NULL},
#endif
};

const sh_shard_dispatch_v1 *shiba30_shard_v1(void) {
    static const sh_shard_dispatch_v1 dispatch = {
#ifdef SHIBA30_INCOMPATIBLE_SHARD
        SH_SHARD_ABI_VERSION + 1,
#else
        SH_SHARD_ABI_VERSION,
#endif
        sizeof(sh_shard_dispatch_v1), "sdk-test", passes,
        sizeof passes / sizeof passes[0]
    };
    return &dispatch;
}
