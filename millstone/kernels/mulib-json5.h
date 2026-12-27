/** @file mulib-json5.h
 * JSON5 finite-value profile. Define MULIB_IMPL_JSON5 in one translation unit.
 * See mulib-data-literal.h and manual/mulib-data-literal.md for limits.
 */
#ifndef MULIB_JSON5_H
#define MULIB_JSON5_H
#include "mulib-data-literal.h"
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_json5_parse(const char *text, size_t length, mulib_json_error_t *error);
char *mulib_json5_write(const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_JSON5) && !defined(MULIB_JSON5_IMPLEMENTED)
#define MULIB_JSON5_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_json5_parse(const char *text, size_t length, mulib_json_error_t *error) {
    return mulib_data_literal_parse(MULIB_LITERAL_JSON5, text, length, error);
}
char *mulib_json5_write(const mulib_json_t *value) {
    return mulib_data_literal_write(MULIB_LITERAL_JSON5, value);
}
#ifdef __cplusplus
}
#endif
#endif
