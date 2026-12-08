#include "cephyrpp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    cephyrpp_options_t options = cephyrpp_options_default(CEPHYRPP_LANG_C11);
    cephyrpp_macro_option_t *macros = calloc((size_t)argc, sizeof(*macros));
    const char **includes = calloc((size_t)argc, sizeof(*includes));
    const char *input_path = NULL, *output_path = NULL;
    int status = 2;
    if (!macros || !includes) goto done;
    options.macros = macros;
    options.include_paths = includes;
    options.plugin_dir = getenv("CEPHYR_PP_PLUGIN_DIR");
    if (options.plugin_dir && !*options.plugin_dir) options.plugin_dir = NULL;
    int read_options = 1;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (read_options && !strcmp(arg, "--")) {
            read_options = 0;
        } else if (read_options && (!strcmp(arg, "-o") || !strcmp(arg, "--plugin-dir"))) {
            if (i + 1 == argc) goto usage;
            if (arg[1] == 'o') output_path = argv[++i];
            else options.plugin_dir = argv[++i];
        } else if (read_options && !strcmp(arg, "-P")) {
            options.emit_line_directives = 0;
        } else if (read_options && !strcmp(arg, "-C")) {
            options.discard_comments = 0;
        } else if (read_options && arg[0] == '-' && arg[1] && strchr("DIU", arg[1])) {
            char option = arg[1];
            const char *value = arg + 2;
            if (!*value && i + 1 < argc) value = argv[++i];
            if (!*value) goto usage;
            if (option == 'I') includes[options.include_count++] = value;
            else macros[options.macro_count++] = (cephyrpp_macro_option_t){option == 'D', value};
        } else if (!input_path && (!read_options || arg[0] != '-' || !strcmp(arg, "-"))) {
            input_path = arg;
        } else {
            goto usage;
        }
    }
    if (!input_path) goto usage;

    FILE *input = !strcmp(input_path, "-") ? stdin : fopen(input_path, "r");
    if (!input) {
        perror(input_path);
        status = 1;
        goto done;
    }
    FILE *output = !output_path || !strcmp(output_path, "-") ? stdout : fopen(output_path, "w");
    if (!output) {
        perror(output_path);
        if (input != stdin) fclose(input);
        status = 1;
        goto done;
    }
    cephyrpp_result_t result = {0};
    status = cephyrpp_preprocess_stream(input, input == stdin ? "<stdin>" : input_path,
                                       output, &options, &result);
    if (status)
        fprintf(stderr, "%s:%ld: %s\n", input_path, result.error_line,
                result.error_message ? result.error_message : cephyrpp_error_string(result.error));
    cephyrpp_result_free(&result);
    if (input != stdin) fclose(input);
    if (output == stdout ? fflush(output) != 0 : fclose(output) != 0)
        status = 1;
    goto done;

usage:
    fputs("usage: cephyrpp [-I dir] [-D name[=value]] [-U name] [-P] [-C]"
          " [--plugin-dir dir] [-o output] input\n", stderr);
done:
    free(macros);
    free(includes);
    return status;
}
