#include "dombuild/service_internal.h"
#include <stdlib.h>

static int html_row(const dbld_package *p, void *arg) {
    FILE *out = arg;
    /* Identity components use a restricted alphabet, suitable for HTML/URLs. */
    fprintf(out, "<tr><td>%s</td><td>%s</td><td><a href='/v1/blobs/%s.tar.gz'>%s</a></td><td>%lld</td></tr>\n",
            p->name, p->version, p->sha256, p->sha256, (long long)p->size);
    return ferror(out) ? -1 : 0;
}
int dbld_registry_view(dbld_store *s, char **out) {
    size_t length = 0;
    FILE *stream = open_memstream(out, &length);
    if (!stream) return dbld_fail(s, "cannot allocate registry view");
    fputs("<!doctype html><html><head><meta charset='utf-8'><title>DOMBuild Registry</title></head>"
          "<body><h1>DOMBuild Registry</h1><table><tr><th>Package</th><th>Version</th><th>SHA-256</th><th>Bytes</th></tr>\n", stream);
    int rc = dbld_pool_search(s, "", html_row, stream);
    fputs("</table></body></html>\n", stream);
    if (fclose(stream)) rc = -1;
    if (rc) { free(*out); *out = NULL; }
    return rc;
}
