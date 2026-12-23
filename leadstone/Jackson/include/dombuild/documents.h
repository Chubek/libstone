#ifndef DOMBUILD_DOCUMENTS_H
#define DOMBUILD_DOCUMENTS_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Returned JSON strings are malloc-owned. No exceptions cross this boundary. */
int dbld_document_parse(const char *text, const char *format, char **json, char *error, size_t capacity);
int dbld_document_load(const char *path, char **json, char *error, size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
