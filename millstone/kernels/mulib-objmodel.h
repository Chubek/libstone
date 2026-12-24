
/** @file mulib-objmodel.h
 * @brief Borrowed common model and validation.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_OBJMODEL_H
#define MULIB_OBJMODEL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-objtarget.h"
#include "mulib-objsection.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{const char *name;size_t section;uint64_t value,size;unsigned binding,visibility;} mulib_objsymbol;
typedef struct{size_t section,symbol;uint64_t offset;uint32_t type;int64_t addend;} mulib_objreloc;
typedef struct{mulib_objtarget target;const mulib_objsection *sections;size_t ns;const mulib_objsymbol *symbols;size_t ny;const mulib_objreloc *relocs;size_t nr;} mulib_objmodel;
static inline int mulib_objmodel_valid(const mulib_objmodel *m){if(!m||!mulib_objtarget_valid(m->target)||(!m->sections&&m->ns)||(!m->symbols&&m->ny)||(!m->relocs&&m->nr))return 0;for(size_t i=0;i<m->ns;i++)if(!mulib_objsection_valid(m->sections+i))return 0;for(size_t i=0;i<m->ny;i++){const mulib_objsymbol *s=m->symbols+i;if(!s->name||s->binding>4||s->visibility>3)return 0;if(s->section!=SIZE_MAX&&(s->section>=m->ns||s->value>m->sections[s->section].memory||s->size>m->sections[s->section].memory-s->value))return 0;}for(size_t i=0;i<m->nr;i++){const mulib_objreloc *r=m->relocs+i;if(r->section>=m->ns||r->symbol>=m->ny||r->offset>m->sections[r->section].size)return 0;}return 1;}
#ifdef __cplusplus
}
#endif
#endif
