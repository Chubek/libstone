/** @file mulib-ion-text.h
 * Ion text JSON-compatible profile. Define MULIB_IMPL_ION_TEXT in one translation unit.
 * See mulib-data-literal.h and manual/mulib-data-literal.md for limits.
 */
#ifndef MULIB_ION_TEXT_H
#define MULIB_ION_TEXT_H
#include "mulib-data-literal.h"
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_ion_text_parse(const char *text, size_t length, mulib_json_error_t *error);
char *mulib_ion_text_write(const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ION_TEXT) && !defined(MULIB_ION_TEXT_IMPLEMENTED)
#define MULIB_ION_TEXT_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_ion_text_parse(const char *text, size_t length, mulib_json_error_t *error) {
    return mulib_data_literal_parse(MULIB_LITERAL_ION, text, length, error);
}
char *mulib_ion_text_write(const mulib_json_t *value) {
    return mulib_data_literal_write(MULIB_LITERAL_ION, value);
}
#ifdef __cplusplus
}
#endif
#endif
