
/** @file mulib-relocdesc.h
 * @brief Scalar relocation descriptor.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_RELOCDESC_H
#define MULIB_RELOCDESC_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{unsigned kind,width,bits,shift,sign,scale;} mulib_relocdesc; /* kind 0=ABS,1=PC,2=BASE */
static inline int mulib_relocdesc_valid(mulib_relocdesc d){return d.kind<=2&&d.width&&d.width<=8&&d.bits&&d.bits<=8*d.width&&d.shift<=8*d.width-d.bits&&d.scale<64&&d.sign<=1;}
#ifdef __cplusplus
}
#endif
#endif
