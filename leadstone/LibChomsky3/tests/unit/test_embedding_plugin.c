/* Standalone test: link with libchomsky3. */
#include "chomsky3/plugin.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>

struct observations {
    chomsky3_context_t *ctx;
    unsigned calls;
    unsigned destroyed;
    unsigned order[4];
};

struct validator {
    struct observations *observed;
    unsigned id;
};

static chomsky3_error_t validate(void *data, const char *pattern,
                                chomsky3_target_t target, chomsky3_flags_t flags) {
    struct validator *validator = data;
    struct observations *observed = validator->observed;
    assert(observed->calls < sizeof(observed->order) / sizeof(observed->order[0]));
    observed->order[observed->calls++] = validator->id;
    assert(flags == CHOMSKY3_FLAG_OPTIMIZE);

    if (strcmp(pattern, "blocked") == 0) {
        assert(target == CHOMSKY3_TARGET_JIT);
        assert(chomsky3_context_unregister_plugin(observed->ctx, "policy") ==
               CHOMSKY3_ERROR_EXEC_INVALID_STATE);
        chomsky3_error_t error = CHOMSKY3_OK;
        assert(chomsky3_compile(observed->ctx, "nested", target, flags, &error) == NULL);
        assert(error == CHOMSKY3_ERROR_EXEC_INVALID_STATE);
        return CHOMSKY3_ERROR_UNSUPPORTED;
    }
    assert(strcmp(pattern, "allowed") == 0);
    assert(target == CHOMSKY3_TARGET_BYTECODE);
    return CHOMSKY3_OK;
}

static void destroy(void *data) {
    struct validator *validator = data;
    unsigned bit = 1u << validator->id;
    assert((validator->observed->destroyed & bit) == 0);
    validator->observed->destroyed |= bit;
}

static void register_validators(struct validator *first, struct validator *second) {
    char name[] = "policy";
    struct {
        chomsky3_plugin_t v1;
        unsigned extra;
    } extension = {
        .v1 = {
            .struct_size = sizeof(extension),
            .abi_version = CHOMSKY3_PLUGIN_ABI_VERSION + 1,
            .name = name,
            .validate_compile = validate,
            .user_data = first,
            .destroy = destroy
        }
    };
    chomsky3_context_t *ctx = first->observed->ctx;
    assert(chomsky3_context_register_plugin(ctx, &extension.v1) ==
           CHOMSKY3_ERROR_IO_VERSION_MISMATCH);
    extension.v1.abi_version = CHOMSKY3_PLUGIN_ABI_VERSION;
    extension.v1.struct_size = offsetof(chomsky3_plugin_t, destroy);
    assert(chomsky3_context_register_plugin(ctx, &extension.v1) ==
           CHOMSKY3_ERROR_INVALID_ARGUMENT);
    extension.v1.struct_size = sizeof(extension);
    assert(chomsky3_context_register_plugin(ctx, &extension.v1) == CHOMSKY3_OK);
    assert(chomsky3_context_register_plugin(ctx, &extension.v1) ==
           CHOMSKY3_ERROR_INVALID_ARGUMENT);

    name[0] = 'P';
    extension.v1.struct_size = sizeof(extension.v1);
    extension.v1.user_data = second;
    assert(chomsky3_context_register_plugin(ctx, &extension.v1) == CHOMSKY3_OK);
}

int main(void) {
    struct observations observed = { .ctx = chomsky3_context_new() };
    assert(observed.ctx);
    struct validator first = { &observed, 0 };
    struct validator second = { &observed, 1 };
    register_validators(&first, &second);
    assert(observed.destroyed == 0);

    chomsky3_error_t error = CHOMSKY3_OK;
    assert(chomsky3_compile(observed.ctx, "blocked", CHOMSKY3_TARGET_JIT,
                           CHOMSKY3_FLAG_OPTIMIZE, &error) == NULL);
    assert(error == CHOMSKY3_ERROR_UNSUPPORTED);
    assert(observed.calls == 1 && observed.order[0] == 0);

    chomsky3_pattern_t *pattern = chomsky3_compile(
        observed.ctx, "allowed", CHOMSKY3_TARGET_BYTECODE, CHOMSKY3_FLAG_OPTIMIZE, &error);
    assert(pattern && error == CHOMSKY3_OK);
    assert(observed.calls == 3 && observed.order[1] == 0 && observed.order[2] == 1);
    assert(chomsky3_context_unregister_plugin(observed.ctx, "policy") == CHOMSKY3_OK);
    assert(chomsky3_context_unregister_plugin(observed.ctx, "policy") ==
           CHOMSKY3_ERROR_INVALID_ARGUMENT);
    assert(observed.destroyed == 1);
    assert(chomsky3_exec(pattern, "allowed", 7, NULL));
    chomsky3_pattern_free(pattern);
    assert(observed.calls == 3);

    pattern = chomsky3_compile(NULL, "blocked", CHOMSKY3_TARGET_BYTECODE,
                               CHOMSKY3_FLAG_NONE, &error);
    assert(pattern && error == CHOMSKY3_OK);
    chomsky3_pattern_free(pattern);
    assert(observed.calls == 3);

    assert(chomsky3_compile(observed.ctx, "blocked", CHOMSKY3_TARGET_JIT,
                           CHOMSKY3_FLAG_OPTIMIZE, &error) == NULL);
    assert(error == CHOMSKY3_ERROR_UNSUPPORTED);
    assert(observed.calls == 4 && observed.order[3] == 1);
    chomsky3_context_free(observed.ctx);
    assert(observed.destroyed == 3);
    return 0;
}
