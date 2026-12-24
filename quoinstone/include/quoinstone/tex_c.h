#ifndef QUOINSTONE_TEX_C_H
#define QUOINSTONE_TEX_C_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ABI 1: symbols and opaque types are versioned independently of the C++ SDK. */
#define QUOINSTONE_TEX_C_ABI_VERSION 1u

typedef struct quointex_v1_engine quointex_v1_engine;
typedef struct quointex_v1_result quointex_v1_result;
typedef struct quointex_v1_options quointex_v1_options;

typedef int32_t quointex_v1_status;
enum {
    QUOINTEX_V1_OK = 0,
    QUOINTEX_V1_INVALID_ARGUMENT = 1,
    QUOINTEX_V1_COMPILE_ERROR = 2,
    QUOINTEX_V1_OUT_OF_MEMORY = 3,
    QUOINTEX_V1_INTERNAL_ERROR = 4
};

typedef int32_t quointex_v1_format;
enum {
    QUOINTEX_V1_PDF = 0,
    QUOINTEX_V1_HTML = 1,
    QUOINTEX_V1_XHTML = 2,
    QUOINTEX_V1_EPUB = 3,
    QUOINTEX_V1_POSTSCRIPT = 4,
    QUOINTEX_V1_MARKDOWN = 5,
    QUOINTEX_V1_TEXT = 6,
    QUOINTEX_V1_DOCIR = 7,
    QUOINTEX_V1_MATHML = 8,
    QUOINTEX_V1_DVI = 9
};

uint32_t quointex_v1_abi_version(void);
quointex_v1_status quointex_v1_engine_create(quointex_v1_engine **out);
void quointex_v1_engine_destroy(quointex_v1_engine *engine);

/* Static, allocation-free interface discovery. A supported format is accepted
   by the API, not a guarantee that every document can be rendered. */
int quointex_v1_format_supported(quointex_v1_format format);
const char *quointex_v1_status_string(quointex_v1_status status);

/* Options are independent of engines and can be reused between calls. Setters
   leave existing values unchanged on failure. Strings are copied, must be
   NUL-terminated, and must not be NULL. */
quointex_v1_status quointex_v1_options_create(quointex_v1_options **out);
void quointex_v1_options_destroy(quointex_v1_options *options);
quointex_v1_status quointex_v1_options_set_format(quointex_v1_options *options,
    quointex_v1_format format);
quointex_v1_status quointex_v1_options_set_language(quointex_v1_options *options,
    const char *language);
quointex_v1_status quointex_v1_options_set_filename(quointex_v1_options *options,
    const char *filename);
/* Dimensions are points. Overrides document geometry and font size. */
quointex_v1_status quointex_v1_options_set_geometry(quointex_v1_options *options,
    double width, double height, double margin, double font_size);
quointex_v1_status quointex_v1_options_set_max_pages(quointex_v1_options *options,
    size_t max_pages);
/* Nonzero selects Quoinstone's semantic PDF/PostScript renderer. */
quointex_v1_status quointex_v1_options_set_semantic(quointex_v1_options *options, int enabled);

/* Same ownership and source rules as quointex_v1_compile. Options must not
   be NULL and may be destroyed after this call returns. */
quointex_v1_status quointex_v1_compile_with_options(quointex_v1_engine *engine,
    const void *source, size_t length, const quointex_v1_options *options,
    quointex_v1_result **out);

/* source may be NULL only if length is zero. On OK or COMPILE_ERROR, *out
   owns a result. On all other statuses it is NULL. No NUL terminator is
   required in source; output is binary and must be read with its length. */
quointex_v1_status quointex_v1_compile(quointex_v1_engine *engine,
    const void *source, size_t length, quointex_v1_format format,
    quointex_v1_result **out);

/* Borrowed pointers remain valid until result_destroy. The error is a
   NUL-terminated diagnostic, empty on success. */
const void *quointex_v1_result_bytes(const quointex_v1_result *result);
size_t quointex_v1_result_size(const quointex_v1_result *result);
const char *quointex_v1_result_error(const quointex_v1_result *result);
size_t quointex_v1_result_pages(const quointex_v1_result *result);
void quointex_v1_result_destroy(quointex_v1_result *result);

#ifdef __cplusplus
}
#endif
#endif
