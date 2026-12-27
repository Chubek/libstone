/** @file mulib-hocon.h
 * HOCON literal configuration profile. Define MULIB_IMPL_HOCON in one translation unit.
 * See mulib-data-literal.h and manual/mulib-data-literal.md for limits.
 */
#ifndef MULIB_HOCON_H
#define MULIB_HOCON_H
#include "mulib-data-literal.h"
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_hocon_parse(const char *text, size_t length, mulib_json_error_t *error);
char *mulib_hocon_write(const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_HOCON) && !defined(MULIB_HOCON_IMPLEMENTED)
#define MULIB_HOCON_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_hocon_parse(const char *text, size_t length, mulib_json_error_t *error) {
    return mulib_data_literal_parse(MULIB_LITERAL_HOCON, text, length, error);
}
char *mulib_hocon_write(const mulib_json_t *value) {
    return mulib_data_literal_write(MULIB_LITERAL_HOCON, value);
}
#ifdef __cplusplus
}
#endif
#endif
