#include <quoinstone/tex_c.h>
#include <assert.h>
#include <string.h>
#include <math.h>

static int contains(const void *data, size_t size, const char *needle) {
    const unsigned char *p = (const unsigned char *)data;
    size_t n = strlen(needle);
    for (size_t i = 0; i + n <= size; ++i)
        if (memcmp(p + i, needle, n) == 0) return 1;
    return 0;
}

int main(void) {
    quointex_v1_engine *engine = NULL;
    quointex_v1_result *result = NULL;
    const char source[] = "Hello C ABI";
    quointex_v1_options *options = NULL;
    assert(quointex_v1_abi_version() == QUOINSTONE_TEX_C_ABI_VERSION);
    assert(quointex_v1_engine_create(NULL) == QUOINTEX_V1_INVALID_ARGUMENT);
    assert(quointex_v1_engine_create(&engine) == QUOINTEX_V1_OK);
    assert(quointex_v1_format_supported(QUOINTEX_V1_TEXT));
    assert(quointex_v1_format_supported(QUOINTEX_V1_DVI));
    assert(!quointex_v1_format_supported(-1));
    assert(!quointex_v1_format_supported(999));
    assert(strcmp(quointex_v1_status_string(QUOINTEX_V1_COMPILE_ERROR), "compile error") == 0);
    assert(strcmp(quointex_v1_status_string(999), "unknown status") == 0);
    assert(quointex_v1_options_create(NULL) == QUOINTEX_V1_INVALID_ARGUMENT);
    assert(quointex_v1_options_create(&options) == QUOINTEX_V1_OK);
    assert(quointex_v1_options_set_format(options, QUOINTEX_V1_TEXT) == QUOINTEX_V1_OK);
    assert(quointex_v1_options_set_format(options, 999) == QUOINTEX_V1_INVALID_ARGUMENT);
    assert(quointex_v1_options_set_language(options, "fr") == QUOINTEX_V1_OK);
    assert(quointex_v1_options_set_filename(options, "example.tex") == QUOINTEX_V1_OK);
    assert(quointex_v1_options_set_filename(options, NULL) == QUOINTEX_V1_INVALID_ARGUMENT);
    assert(quointex_v1_options_set_geometry(options, 500, 700, 40, 12) == QUOINTEX_V1_OK);
    assert(quointex_v1_options_set_geometry(options, NAN, 700, 40, 12) == QUOINTEX_V1_INVALID_ARGUMENT);
    assert(quointex_v1_options_set_geometry(options, 500, 700, 250, 12) == QUOINTEX_V1_INVALID_ARGUMENT);
    assert(quointex_v1_options_set_max_pages(options, 0) == QUOINTEX_V1_INVALID_ARGUMENT);
    assert(quointex_v1_options_set_max_pages(options, 10) == QUOINTEX_V1_OK);
    assert(quointex_v1_compile_with_options(engine, source, sizeof(source)-1, options, &result) == QUOINTEX_V1_OK);
    assert(memcmp(quointex_v1_result_bytes(result), source, sizeof(source)-1) == 0);
    quointex_v1_result_destroy(result);
    assert(quointex_v1_options_set_format(options, QUOINTEX_V1_HTML) == QUOINTEX_V1_OK);
    assert(quointex_v1_compile_with_options(engine, source, sizeof(source)-1, options, &result) == QUOINTEX_V1_OK);
    assert(contains(quointex_v1_result_bytes(result), quointex_v1_result_size(result), "lang=\"fr\""));
    quointex_v1_result_destroy(result);
    assert(quointex_v1_options_set_format(options, QUOINTEX_V1_PDF) == QUOINTEX_V1_OK);
    assert(quointex_v1_compile_with_options(engine, source, sizeof(source)-1, options, &result) == QUOINTEX_V1_OK);
    assert(contains(quointex_v1_result_bytes(result), quointex_v1_result_size(result), "/MediaBox [0 0 500.000000 700.000000]"));
    quointex_v1_result_destroy(result);
    assert(quointex_v1_options_set_math_font(options, NULL) == QUOINTEX_V1_INVALID_ARGUMENT);
    assert(quointex_v1_options_set_math_font(options, "/nonexistent/math-font.ttf") == QUOINTEX_V1_OK);
    assert(quointex_v1_compile_with_options(engine, "$x$", 3, options, &result) == QUOINTEX_V1_COMPILE_ERROR);
    quointex_v1_result_destroy(result);
    assert(quointex_v1_options_set_math_font(options, "") == QUOINTEX_V1_OK);
    assert(quointex_v1_compile_with_options(engine, "$x$", 3, options, &result) == QUOINTEX_V1_OK);
    quointex_v1_result_destroy(result);
    result = (quointex_v1_result *)engine;
    assert(quointex_v1_compile_with_options(engine, source, sizeof(source)-1, NULL, &result) == QUOINTEX_V1_INVALID_ARGUMENT && !result);
    quointex_v1_options_destroy(options);
    quointex_v1_options_destroy(NULL);
    assert(quointex_v1_compile(engine, source, sizeof(source)-1,
                               QUOINTEX_V1_TEXT, &result) == QUOINTEX_V1_OK);
    assert(quointex_v1_result_size(result) >= sizeof(source)-1);
    assert(memcmp(quointex_v1_result_bytes(result), source, sizeof(source)-1) == 0);
    assert(!*quointex_v1_result_error(result));
    quointex_v1_result_destroy(result);

    assert(quointex_v1_compile(engine, "\\unknown", 8,
                               QUOINTEX_V1_HTML, &result) == QUOINTEX_V1_COMPILE_ERROR);
    assert(result && *quointex_v1_result_error(result));
    quointex_v1_result_destroy(result);
    result = (quointex_v1_result *)engine;
    assert(quointex_v1_compile(engine, NULL, 1, QUOINTEX_V1_TEXT, &result)
           == QUOINTEX_V1_INVALID_ARGUMENT && !result);
    assert(quointex_v1_compile(engine, source, sizeof(source)-1,
                                (quointex_v1_format)999, &result)
           == QUOINTEX_V1_INVALID_ARGUMENT && !result);
    const char etex[] = "\\ifnum\\numexpr20+22\\relax=42 e-TeX\\else\\errmessage{Bad result}\\fi\\bye";
    assert(quointex_v1_compile(engine, etex, sizeof(etex)-1,
                               QUOINTEX_V1_DVI, &result) == QUOINTEX_V1_OK);
    assert(quointex_v1_result_pages(result) == 1);
    assert(quointex_v1_result_size(result) >= 2 &&
           memcmp(quointex_v1_result_bytes(result), "\xF7\x02", 2) == 0);
    quointex_v1_result_destroy(result);
    assert(quointex_v1_compile(engine, source, sizeof(source)-1,
                               QUOINTEX_V1_EPUB, &result) == QUOINTEX_V1_OK);
    assert(quointex_v1_result_size(result) > 4);
    assert(memcmp(quointex_v1_result_bytes(result), "PK\003\004", 4) == 0);
    quointex_v1_engine_destroy(engine);
    /* A result is independent of its engine. */
    assert(quointex_v1_result_size(result) > 4);
    quointex_v1_result_destroy(result);
    quointex_v1_engine_destroy(NULL);
    quointex_v1_result_destroy(NULL);
    return 0;
}
