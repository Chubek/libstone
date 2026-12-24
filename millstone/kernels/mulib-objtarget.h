
/** @file mulib-objtarget.h
 * @brief Target format and machine validation.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_OBJTARGET_H
#define MULIB_OBJTARGET_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{unsigned format,machine,bits,be;} mulib_objtarget; /* format: ELF=1, COFF=2, Mach-O=3, Wasm=4 */
static inline int mulib_objtarget_valid(mulib_objtarget t){if(t.format<1||t.format>4||t.be>1)return 0;switch(t.machine){case 3:case 40:return t.bits==32;case 62:case 183:return t.bits==64;case 243:return t.bits==32||t.bits==64;default:return t.format==4&&(t.bits==32||t.bits==64);}}
#ifdef __cplusplus
}
#endif
#endif
