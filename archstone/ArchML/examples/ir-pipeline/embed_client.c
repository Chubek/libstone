/* Minimal argv-free client for the generated ArchMLEmbed API. */
#include "ArchMLEmbed.h"

#include <stdio.h>

int main(void) {
    ArchMLEmbedOptions options;
    ArchMLEmbedResult result;
#ifdef ARCHML_ORACLE_ENABLED
    ArchMLOracleOptions oracle;
#endif

    archml_embed_options_init(&options);
#ifdef ARCHML_ORACLE_ENABLED
    archml_oracle_options_init(&oracle);
#endif
    options.rewrite = ARCHML_EMBED_REWRITE_EGRAPH;
    options.dialect = ARCHML_EMBED_DIALECT_GAS;
    options.output_path = "Program.embed.s";
    options.artifact_policy = ARCHML_EMBED_ARTIFACTS_DISCARD;
#ifdef ARCHML_ORACLE_ENABLED
    options.oracle = &oracle; /* Explicitly inactive: socket_path is NULL. */
#endif

    if (archml_embed_run(&options, &result) != ARCHML_EMBED_STATUS_OK) {
        (void)fprintf(
            stderr, "embedded pipeline failed at stage %u: %s\n",
            result.stage_valid ? (unsigned)result.stage : 0u,
            result.diagnostic);
        return 1;
    }
    return 0;
}
