#include "sequentir/extension.h"
#include <stdio.h>
#include <stdlib.h>

static uint32_t live_instances;

SEQ_EXTENSION_EXPORT uint32_t seq_fixture_live(void) {
    return live_instances;
}

SEQ_EXTENSION_EXPORT uint32_t seq_fixture_mix(uint32_t first, uint8_t subtract, uint32_t second) {
    return subtract ? first - second : first + second;
}

SEQ_EXTENSION_EXPORT uint8_t seq_fixture_nonzero(uint32_t word) {
    return word != 0;
}

SEQ_EXTENSION_EXPORT uint8_t seq_fixture_invalid_bool(void) {
    return 2;
}

#ifndef SEQUENTIR_FIXTURE_NO_QUERY
static int initialize(void **state) {
    uint32_t *calls = calloc(1, sizeof(*calls));
    if (!calls) return 7;
    *state = calls;
    ++live_instances;
    return 0;
}

static void finalize(void *state) {
    if (state) {
        --live_instances;
        free(state);
    }
}

static int count(void *state, const seq_extension_host_v1 *host, seq_context *ctx,
                 const char *input, seq_sink output, void *user) {
    char text[32];
    int size;
    uint32_t *calls = state;
    (void)ctx;
    (void)input;
    if (host->abi_version != SEQ_EXTENSION_ABI_VERSION || host->struct_size < sizeof(*host)) return 1;
    size = snprintf(text, sizeof(text), "%lu", (unsigned long)++*calls);
    return size < 0 || (size_t)size >= sizeof(text) ? 1 : output(user, text, (size_t)size);
}

static int version(void *state, const seq_extension_host_v1 *host, seq_context *ctx,
                   const char *input, seq_sink output, void *user) {
    (void)state;
    return host->invoke(ctx, "std.version.get", input, output, user);
}

SEQ_EXTENSION_EXPORT const seq_extension_v1 *seq_extension_query_v1(void) {
    static const seq_extension_export_v1 exports[] = {
        {"fixture.count", count},
        {"fixture.version", version},
    };
    static const seq_extension_v1 extension = {
        SEQ_EXTENSION_ABI_VERSION, sizeof(seq_extension_v1), "fixture",
        sizeof(exports) / sizeof(exports[0]), exports, initialize, finalize,
    };
    return &extension;
}
#endif
