
/** @file mulib-objsection.h
 * @brief Section extent validation.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_OBJSECTION_H
#define MULIB_OBJSECTION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{const char *name;const unsigned char *data;size_t size;uint64_t memory,align,flags;} mulib_objsection;
static inline int mulib_objsection_valid(const mulib_objsection *s){return s&&s->name&&*s->name&&(!s->size||s->data)&&s->memory>=s->size&&s->align&&!(s->align&(s->align-1));}
#ifdef __cplusplus
}
#endif
#endif
