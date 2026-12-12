/** @file mulib-pdfstructure.h
 * @brief PDF 1.4 object assembly, stream serialization and structure registry.
 * ISO C11, no third-party libraries. Define MULIB_IMPL_PDFSTRUCTURE once.
 * Public implementation depends on mulib-typecore.h (MULIB_IMPL_TYPECORE).
 * See manual/mulib-pdfstructure.md for scope and limitations.
 */
#ifndef MULIB_PDFSTRUCTURE_H
#define MULIB_PDFSTRUCTURE_H
#include "mulib-typecore.h"
#include <math.h>
#include <ctype.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_pdfstructure_entry { char *key; char *value; } mulib_pdfstructure_entry_t;
typedef struct mulib_pdfstructure_table { mulib_pdfstructure_entry_t *entries; size_t count, capacity; } mulib_pdfstructure_table_t;
void mulib_pdfstructure_destroy(mulib_pdfstructure_table_t *table);
int mulib_pdfstructure_set(mulib_pdfstructure_table_t *table, const char *key, const char *value);
const char *mulib_pdfstructure_get(const mulib_pdfstructure_table_t *table, const char *key);
int mulib_pdfstructure_erase(mulib_pdfstructure_table_t *table, const char *key);
int mulib_pdfstructure_stream(mulib_typecore_slice_t data, mulib_typecore_buf_t *out);
int mulib_pdfstructure_write(const mulib_typecore_slice_t *objects, size_t count,
                             size_t root, size_t info, mulib_typecore_buf_t *out);
#ifdef __cplusplus
}
#endif
#endif /* MULIB_PDFSTRUCTURE_H */
#if defined(MULIB_IMPL_PDFSTRUCTURE) && !defined(MULIB_PDFSTRUCTURE_H_IMPLEMENTED)
#define MULIB_PDFSTRUCTURE_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
static char *mulib_pdfstructure_copy_(const char *s){size_t n=strlen(s);if(n==SIZE_MAX)return NULL;char *p=(char*)malloc(n+1);if(p)memcpy(p,s,n+1);return p;}
void mulib_pdfstructure_destroy(mulib_pdfstructure_table_t *t){if(!t)return;for(size_t i=0;i<t->count;i++){free(t->entries[i].key);free(t->entries[i].value);}free(t->entries);memset(t,0,sizeof(*t));}
const char *mulib_pdfstructure_get(const mulib_pdfstructure_table_t *t,const char *key){if(!t||!key)return NULL;for(size_t i=0;i<t->count;i++)if(!strcmp(t->entries[i].key,key))return t->entries[i].value;return NULL;}
int mulib_pdfstructure_set(mulib_pdfstructure_table_t *t,const char *key,const char *value){if(!t||!key||!value||!*key)return 0;char *v=mulib_pdfstructure_copy_(value);if(!v)return 0;
 for(size_t i=0;i<t->count;i++)if(!strcmp(t->entries[i].key,key)){free(t->entries[i].value);t->entries[i].value=v;return 1;}
 char *k=mulib_pdfstructure_copy_(key);if(!k){free(v);return 0;}
 if(t->count==t->capacity){if(t->capacity>SIZE_MAX/sizeof(*t->entries)/2){free(k);free(v);return 0;}size_t c=t->capacity?t->capacity*2:8;void *p=realloc(t->entries,c*sizeof(*t->entries));if(!p){free(k);free(v);return 0;}t->entries=(mulib_pdfstructure_entry_t*)p;t->capacity=c;}
 t->entries[t->count++]=(mulib_pdfstructure_entry_t){k,v};return 1;}
int mulib_pdfstructure_erase(mulib_pdfstructure_table_t *t,const char *key){if(!t||!key)return 0;for(size_t i=0;i<t->count;i++)if(!strcmp(t->entries[i].key,key)){free(t->entries[i].key);free(t->entries[i].value);memmove(t->entries+i,t->entries+i+1,(t->count-i-1)*sizeof(*t->entries));t->count--;return 1;}return 0;}

#include "detail/mulib-pdfemit.h"

int mulib_pdfstructure_stream(mulib_typecore_slice_t data, mulib_typecore_buf_t *out)
{
    mulib_typecore_buf_t b = {0};
    if (!out || (!data.data && data.size)) return 0;
    int ok = mulib_pdfemit_fmt(&b, "<< /Length %zu >>\nstream\n", data.size) &&
             (!data.size || mulib_typecore_append(&b, data.data, data.size)) &&
             mulib_typecore_text(&b, "\nendstream");
    return mulib_pdfemit_finish(out, &b, ok);
}

int mulib_pdfstructure_write(const mulib_typecore_slice_t *objects, size_t count,
                             size_t root, size_t info, mulib_typecore_buf_t *out)
{
    if (!objects || !out || out->size || !root || root > count || info > count ||
        info == root || count > 1000000 || count > SIZE_MAX / sizeof(size_t)) return 0;
    size_t *offset = (size_t *)malloc(count * sizeof(size_t));
    if (!offset) return 0;
    mulib_typecore_buf_t b = {0};
    int ok = mulib_typecore_text(&b, "%PDF-1.4\n%\342\343\317\323\n");
    for (size_t i = 0; ok && i < count; ++i) {
        offset[i] = b.size;
        ok = objects[i].data && objects[i].size && b.size <= UINT32_MAX &&
             objects[i].size <= UINT32_MAX - b.size &&
             mulib_pdfemit_fmt(&b, "%zu 0 obj\n", i + 1) &&
             mulib_typecore_append(&b, objects[i].data, objects[i].size) &&
             mulib_typecore_text(&b, "\nendobj\n");
    }
    size_t xref = b.size;
    ok = ok && xref <= UINT32_MAX &&
         mulib_pdfemit_fmt(&b, "xref\n0 %zu\n0000000000 65535 f \n", count + 1);
    for (size_t i = 0; ok && i < count; ++i)
        ok = mulib_pdfemit_fmt(&b, "%010zu 00000 n \n", offset[i]);
    free(offset);
    ok = ok && mulib_pdfemit_fmt(&b, "trailer\n<< /Size %zu /Root %zu 0 R", count + 1, root) &&
         (!info || mulib_pdfemit_fmt(&b, " /Info %zu 0 R", info)) &&
         mulib_pdfemit_fmt(&b, " >>\nstartxref\n%zu\n%%%%EOF\n", xref);
    return mulib_pdfemit_finish(out, &b, ok);
}
#ifdef __cplusplus
}
#endif
#endif
