#include <qmr/qmr_abi.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    if (qmr_abi_version() != QMR_ABI_VERSION) {
        fputs("QMR ABI version mismatch\n", stderr);
        return 1;
    }
    /* NULL limits selects the defaults, including the wall-clock deadline. */
    qmr_engine *engine = qmr_engine_create(NULL, QMR_CODEC_HTML);
    if (!engine) {
        fputs("cannot create QMR engine\n", stderr);
        return 1;
    }
    const char *keys[] = {"name"};
    const char *values[] = {"Ada & Grace"};
    char *output = NULL;
    char *error = NULL;
    int status = qmr_engine_render(engine, "Hello, {{ data.name }}!\n", "c-example.qmr",
                                   keys, values, 1, &output, &error);
    if (status != 0) {
        fprintf(stderr, "%s\n", error ? error : "QMR render failed");
    } else if (!output || strcmp(output, "Hello, Ada &amp; Grace!\n") != 0) {
        fputs("unexpected rendered output\n", stderr);
        status = 1;
    } else {
        fputs(output, stdout);
    }
    /* Both buffers belong to the ABI, not to the engine. NULL is accepted. */
    qmr_free(output);
    qmr_free(error);
    qmr_engine_destroy(engine);
    return status == 0 ? 0 : 1;
}
