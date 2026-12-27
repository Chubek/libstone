/** @file mulib-cue.h
 * CUE literal configuration profile. Define MULIB_IMPL_CUE in one translation unit.
 * See mulib-data-literal.h and manual/mulib-data-literal.md for limits.
 */
#ifndef MULIB_CUE_H
#define MULIB_CUE_H
#include "mulib-data-literal.h"
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_cue_parse(const char *text, size_t length, mulib_json_error_t *error);
char *mulib_cue_write(const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CUE) && !defined(MULIB_CUE_IMPLEMENTED)
#define MULIB_CUE_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_cue_parse(const char *text, size_t length, mulib_json_error_t *error) {
    return mulib_data_literal_parse(MULIB_LITERAL_CUE, text, length, error);
}
char *mulib_cue_write(const mulib_json_t *value) {
    return mulib_data_literal_write(MULIB_LITERAL_CUE, value);
}
#ifdef __cplusplus
}
#endif
#endif
