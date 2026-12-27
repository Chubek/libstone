/** @file mulib-edn.h
 * EDN JSON-compatible literal profile. Define MULIB_IMPL_EDN in one translation unit.
 * See mulib-data-literal.h and manual/mulib-data-literal.md for limits.
 */
#ifndef MULIB_EDN_H
#define MULIB_EDN_H
#include "mulib-data-literal.h"
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_edn_parse(const char *text, size_t length, mulib_json_error_t *error);
char *mulib_edn_write(const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_EDN) && !defined(MULIB_EDN_IMPLEMENTED)
#define MULIB_EDN_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_edn_parse(const char *text, size_t length, mulib_json_error_t *error) {
    return mulib_data_literal_parse(MULIB_LITERAL_EDN, text, length, error);
}
char *mulib_edn_write(const mulib_json_t *value) {
    return mulib_data_literal_write(MULIB_LITERAL_EDN, value);
}
#ifdef __cplusplus
}
#endif
#endif
