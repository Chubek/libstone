/** @file mulib-jsonc.h
 * JSON with comments. Define MULIB_IMPL_JSONC in one translation unit.
 * See mulib-data-literal.h and manual/mulib-data-literal.md for limits.
 */
#ifndef MULIB_JSONC_H
#define MULIB_JSONC_H
#include "mulib-data-literal.h"
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_jsonc_parse(const char *text, size_t length, mulib_json_error_t *error);
char *mulib_jsonc_write(const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_JSONC) && !defined(MULIB_JSONC_IMPLEMENTED)
#define MULIB_JSONC_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_jsonc_parse(const char *text, size_t length, mulib_json_error_t *error) {
    return mulib_data_literal_parse(MULIB_LITERAL_JSONC, text, length, error);
}
char *mulib_jsonc_write(const mulib_json_t *value) {
    return mulib_data_literal_write(MULIB_LITERAL_JSONC, value);
}
#ifdef __cplusplus
}
#endif
#endif
