#include "dombuild/service_internal.h"
#include <stdlib.h>
#include <string.h>

static void json_string(FILE *out, const char *value) {
    fputc('"', out);
    for (const unsigned char *p = (const unsigned char *)value; *p; ++p) {
        if (*p == '"' || *p == '\\') fprintf(out, "\\%c", *p);
        else if (*p < 32) fprintf(out, "\\u%04x", *p);
        else fputc(*p, out);
    }
    fputc('"', out);
}
struct json_rows { FILE *out; int first; };
static int row(const dbld_package *p, void *arg) {
    struct json_rows *rows = arg;
    if (!rows->first) fputc(',', rows->out);
    rows->first = 0;
    fputs("{\"name\":", rows->out); json_string(rows->out, p->name);
    fputs(",\"version\":", rows->out); json_string(rows->out, p->version);
    fputs(",\"sha256\":", rows->out); json_string(rows->out, p->sha256);
    fputs(",\"source\":", rows->out); json_string(rows->out, p->source);
    fprintf(rows->out, ",\"size\":%lld}", (long long)p->size);
    return ferror(rows->out) ? -1 : 0;
}
int dbld_registry_catalogue(dbld_store *s, const char *query, char **out) {
    size_t length = 0; *out = NULL;
    FILE *stream = open_memstream(out, &length);
    if (!stream) return dbld_fail(s, "cannot allocate catalogue response");
    struct json_rows rows = {stream, 1};
    fputc('[', stream);
    int rc = dbld_pool_search(s, query, row, &rows);
    fputs("]\n", stream);
    if (fclose(stream)) rc = -1;
    if (rc) { free(*out); *out = NULL; }
    return rc;
}
