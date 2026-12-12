/** @file mulib-pdfoutline.h
 * @brief Flat outline tree serialization and bookmark registry.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFOUTLINE once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdfoutline.md for scope and limitations.
 */
#ifndef MULIB_PDFOUTLINE_H
#define MULIB_PDFOUTLINE_H
#include "mulib-typecore.h"
#include <math.h>
#include <ctype.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_pdfoutline_entry { char *key; char *value; } mulib_pdfoutline_entry_t;
typedef struct mulib_pdfoutline_table { mulib_pdfoutline_entry_t *entries; size_t count, capacity; } mulib_pdfoutline_table_t;
void mulib_pdfoutline_destroy(mulib_pdfoutline_table_t *table);
int mulib_pdfoutline_set(mulib_pdfoutline_table_t *table, const char *key, const char *value);
const char *mulib_pdfoutline_get(const mulib_pdfoutline_table_t *table, const char *key);
int mulib_pdfoutline_erase(mulib_pdfoutline_table_t *table, const char *key);
int mulib_pdfoutline_root(size_t first, size_t count, mulib_typecore_buf_t *out);
int mulib_pdfoutline_item(size_t parent, size_t first, size_t count, size_t index,
                          size_t page, const char *title, mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFOUTLINE_H */
#if defined(MULIB_IMPL_PDFOUTLINE) && !defined(MULIB_PDFOUTLINE_H_IMPLEMENTED)
#define MULIB_PDFOUTLINE_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
static char *mulib_pdfoutline_copy_(const char *s){size_t n=strlen(s);if(n==SIZE_MAX)return NULL;char *p=(char*)malloc(n+1);if(p)memcpy(p,s,n+1);return p;}
void mulib_pdfoutline_destroy(mulib_pdfoutline_table_t *t){if(!t)return;for(size_t i=0;i<t->count;i++){free(t->entries[i].key);free(t->entries[i].value);}free(t->entries);memset(t,0,sizeof(*t));}
const char *mulib_pdfoutline_get(const mulib_pdfoutline_table_t *t,const char *key){if(!t||!key)return NULL;for(size_t i=0;i<t->count;i++)if(!strcmp(t->entries[i].key,key))return t->entries[i].value;return NULL;}
int mulib_pdfoutline_set(mulib_pdfoutline_table_t *t,const char *key,const char *value){if(!t||!key||!value||!*key)return 0;char *v=mulib_pdfoutline_copy_(value);if(!v)return 0;
 for(size_t i=0;i<t->count;i++)if(!strcmp(t->entries[i].key,key)){free(t->entries[i].value);t->entries[i].value=v;return 1;}
 char *k=mulib_pdfoutline_copy_(key);if(!k){free(v);return 0;}
 if(t->count==t->capacity){if(t->capacity>SIZE_MAX/sizeof(*t->entries)/2){free(k);free(v);return 0;}size_t c=t->capacity?t->capacity*2:8;void *p=realloc(t->entries,c*sizeof(*t->entries));if(!p){free(k);free(v);return 0;}t->entries=(mulib_pdfoutline_entry_t*)p;t->capacity=c;}
 t->entries[t->count++]=(mulib_pdfoutline_entry_t){k,v};return 1;}
int mulib_pdfoutline_erase(mulib_pdfoutline_table_t *t,const char *key){if(!t||!key)return 0;for(size_t i=0;i<t->count;i++)if(!strcmp(t->entries[i].key,key)){free(t->entries[i].key);free(t->entries[i].value);memmove(t->entries+i,t->entries+i+1,(t->count-i-1)*sizeof(*t->entries));t->count--;return 1;}return 0;}

#include "detail/mulib-pdfemit.h"

int mulib_pdfoutline_root(size_t first, size_t count, mulib_typecore_buf_t *out)
{
    if (!first || !count || first > 1000000 || count > 1000001 - first) return 0;
    mulib_typecore_buf_t b = {0};
    int ok = mulib_pdfemit_fmt(&b, "<< /Type /Outlines /First %zu 0 R /Last %zu 0 R /Count %zu >>",
                               first, first + count - 1, count);
    return mulib_pdfemit_finish(out, &b, ok);
}

int mulib_pdfoutline_item(size_t parent, size_t first, size_t count, size_t index,
                          size_t page, const char *title, mulib_typecore_buf_t *out)
{
    if (!parent || !page || !first || index >= count || first > 1000000 ||
        count > 1000001 - first || (parent >= first && parent < first + count)) return 0;
    mulib_typecore_buf_t b = {0};
    size_t id = first + index;
    int ok = mulib_typecore_text(&b, "<< /Title ") && mulib_pdfemit_string(&b, title) &&
             mulib_pdfemit_fmt(&b, " /Parent %zu 0 R /Dest [%zu 0 R /Fit]", parent, page) &&
             (!index || mulib_pdfemit_fmt(&b, " /Prev %zu 0 R", id - 1)) &&
             (index + 1 == count || mulib_pdfemit_fmt(&b, " /Next %zu 0 R", id + 1)) &&
             mulib_typecore_text(&b, " >>");
    return mulib_pdfemit_finish(out, &b, ok);
}
#ifdef __cplusplus
}
#endif
#endif
