/** @file mulib-ron.h
 * RON JSON-compatible literal profile. Define MULIB_IMPL_RON in one translation unit.
 * See mulib-data-literal.h and manual/mulib-data-literal.md for limits.
 */
#ifndef MULIB_RON_H
#define MULIB_RON_H
#include "mulib-data-literal.h"
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_ron_parse(const char *text, size_t length, mulib_json_error_t *error);
char *mulib_ron_write(const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RON) && !defined(MULIB_RON_IMPLEMENTED)
#define MULIB_RON_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_ron_parse(const char *text, size_t length, mulib_json_error_t *error) {
    return mulib_data_literal_parse(MULIB_LITERAL_RON, text, length, error);
}
char *mulib_ron_write(const mulib_json_t *value) {
    return mulib_data_literal_write(MULIB_LITERAL_RON, value);
}
#ifdef __cplusplus
}
#endif
#endif
