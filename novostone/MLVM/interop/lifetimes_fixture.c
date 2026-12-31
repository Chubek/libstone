#include "sequentir/extension.h"
#include <stdlib.h>

/* Deliberately fail after allocating state. SequentIR must run finalize even
 * when initialization did not commit, and MLVM must allow a later retry. */
static int initialize(void **state) {
    *state = malloc(1);
    return 17;
}

static void finalize(void *state) {
    free(state);
}

static int invoke(void *state, const seq_extension_host_v1 *host, seq_context *context,
                  const char *input, seq_sink output, void *user) {
    (void)state; (void)host; (void)context; (void)input;
    return output(user, "unexpected", 10);
}

SEQ_EXTENSION_EXPORT const seq_extension_v1 *seq_extension_query_v1(void) {
    static const seq_extension_export_v1 entries[] = {{"fixture.count", invoke}};
    static const seq_extension_v1 descriptor = {
        SEQ_EXTENSION_ABI_VERSION, sizeof(seq_extension_v1), "fixture",
        1, entries, initialize, finalize
    };
    return &descriptor;
}
