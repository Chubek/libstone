/** @file mulib-pdfmetadata.h
 * @brief Document Info dictionary emission and metadata registry.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFMETADATA once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdfmetadata.md for scope and limitations.
 */
#ifndef MULIB_PDFMETADATA_H
#define MULIB_PDFMETADATA_H
#include "mulib-typecore.h"
#include <math.h>
#include <ctype.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_pdfmetadata_entry { char *key; char *value; } mulib_pdfmetadata_entry_t;
typedef struct mulib_pdfmetadata_table { mulib_pdfmetadata_entry_t *entries; size_t count, capacity; } mulib_pdfmetadata_table_t;
void mulib_pdfmetadata_destroy(mulib_pdfmetadata_table_t *table);
int mulib_pdfmetadata_set(mulib_pdfmetadata_table_t *table, const char *key, const char *value);
const char *mulib_pdfmetadata_get(const mulib_pdfmetadata_table_t *table, const char *key);
int mulib_pdfmetadata_erase(mulib_pdfmetadata_table_t *table, const char *key);
int mulib_pdfmetadata_info(const mulib_pdfmetadata_table_t *t, mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFMETADATA_H */
#if defined(MULIB_IMPL_PDFMETADATA) && !defined(MULIB_PDFMETADATA_H_IMPLEMENTED)
#define MULIB_PDFMETADATA_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
static char *mulib_pdfmetadata_copy_(const char *s){size_t n=strlen(s);if(n==SIZE_MAX)return NULL;char *p=(char*)malloc(n+1);if(p)memcpy(p,s,n+1);return p;}
void mulib_pdfmetadata_destroy(mulib_pdfmetadata_table_t *t){if(!t)return;for(size_t i=0;i<t->count;i++){free(t->entries[i].key);free(t->entries[i].value);}free(t->entries);memset(t,0,sizeof(*t));}
const char *mulib_pdfmetadata_get(const mulib_pdfmetadata_table_t *t,const char *key){if(!t||!key)return NULL;for(size_t i=0;i<t->count;i++)if(!strcmp(t->entries[i].key,key))return t->entries[i].value;return NULL;}
int mulib_pdfmetadata_set(mulib_pdfmetadata_table_t *t,const char *key,const char *value){if(!t||!key||!value||!*key)return 0;char *v=mulib_pdfmetadata_copy_(value);if(!v)return 0;
 for(size_t i=0;i<t->count;i++)if(!strcmp(t->entries[i].key,key)){free(t->entries[i].value);t->entries[i].value=v;return 1;}
 char *k=mulib_pdfmetadata_copy_(key);if(!k){free(v);return 0;}
 if(t->count==t->capacity){if(t->capacity>SIZE_MAX/sizeof(*t->entries)/2){free(k);free(v);return 0;}size_t c=t->capacity?t->capacity*2:8;void *p=realloc(t->entries,c*sizeof(*t->entries));if(!p){free(k);free(v);return 0;}t->entries=(mulib_pdfmetadata_entry_t*)p;t->capacity=c;}
 t->entries[t->count++]=(mulib_pdfmetadata_entry_t){k,v};return 1;}
int mulib_pdfmetadata_erase(mulib_pdfmetadata_table_t *t,const char *key){if(!t||!key)return 0;for(size_t i=0;i<t->count;i++)if(!strcmp(t->entries[i].key,key)){free(t->entries[i].key);free(t->entries[i].value);memmove(t->entries+i,t->entries+i+1,(t->count-i-1)*sizeof(*t->entries));t->count--;return 1;}return 0;}

#include "detail/mulib-pdfemit.h"

int mulib_pdfmetadata_info(const mulib_pdfmetadata_table_t *t, mulib_typecore_buf_t *out)
{
    static const char *const keys[] = {"Title","Author","Subject","Keywords","Creator","Producer"};
    if (!t || !out) return 0;
    mulib_typecore_buf_t b = {0};
    int ok = mulib_typecore_text(&b, "<<");
    for (size_t i = 0; ok && i < t->count; ++i) {
        const char *key = t->entries[i].key;
        size_t j = 0;
        while (j < sizeof keys / sizeof *keys && strcmp(keys[j], key)) ++j;
        ok = j < sizeof keys / sizeof *keys &&
             mulib_pdfemit_fmt(&b, " /%s ", key) &&
             mulib_pdfemit_string(&b, t->entries[i].value);
    }
    return mulib_pdfemit_finish(out, &b, ok && mulib_typecore_text(&b, " >>"));
}
#ifdef __cplusplus
}
#endif
#endif
