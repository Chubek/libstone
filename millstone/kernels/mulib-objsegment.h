
/** @file mulib-objsegment.h
 * @brief Load segment extent validation.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_OBJSEGMENT_H
#define MULIB_OBJSEGMENT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t offset,address,filesz,memsz,align;unsigned flags;} mulib_objsegment;
static inline int mulib_objsegment_valid(mulib_objsegment s){return s.filesz<=s.memsz&&s.offset<=UINT64_MAX-s.filesz&&s.address<=UINT64_MAX-s.memsz&&s.align&&!(s.align&(s.align-1))&&(s.offset&(s.align-1))==(s.address&(s.align-1))&&!(s.flags&~7u);}
#ifdef __cplusplus
}
#endif
#endif
