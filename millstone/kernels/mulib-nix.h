/** @file mulib-nix.h
 * Nix literal data subset. Define MULIB_IMPL_NIX in one translation unit.
 * See mulib-data-literal.h and manual/mulib-data-literal.md for limits.
 */
#ifndef MULIB_NIX_H
#define MULIB_NIX_H
#include "mulib-data-literal.h"
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_nix_parse(const char *text, size_t length, mulib_json_error_t *error);
char *mulib_nix_write(const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NIX) && !defined(MULIB_NIX_IMPLEMENTED)
#define MULIB_NIX_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
mulib_json_t *mulib_nix_parse(const char *text, size_t length, mulib_json_error_t *error) {
    return mulib_data_literal_parse(MULIB_LITERAL_NIX, text, length, error);
}
char *mulib_nix_write(const mulib_json_t *value) {
    return mulib_data_literal_write(MULIB_LITERAL_NIX, value);
}
#ifdef __cplusplus
}
#endif
#endif
