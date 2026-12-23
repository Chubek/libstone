#include "dombuild/service_internal.h"
#include <openssl/evp.h>
#include <string.h>
#include <sys/stat.h>

int dbld_sha256(const char *path, char digest[65]) {
    FILE *in = fopen(path, "rb");
    if (!in) return -1;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    int rc = ctx && EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) == 1 ? 0 : -1;
    unsigned char buf[65536], hash[32]; size_t n; unsigned len;
    while (!rc && (n = fread(buf, 1, sizeof buf, in)))
        if (EVP_DigestUpdate(ctx, buf, n) != 1) rc = -1;
    if (ferror(in) || (!rc && EVP_DigestFinal_ex(ctx, hash, &len) != 1)) rc = -1;
    if (!rc) {
        for (unsigned i = 0; i < 32; ++i) snprintf(digest + i * 2, 3, "%02x", hash[i]);
    }
    EVP_MD_CTX_free(ctx); fclose(in); return rc;
}
int dbld_pool_verify(dbld_store *s, const dbld_package *p) {
    char hash[65]; struct stat st;
    if (stat(p->path, &st) || st.st_size != p->size || dbld_sha256(p->path, hash) || strcmp(hash, p->sha256))
        return dbld_fail(s, "payload integrity failure: %s@%s", p->name, p->version);
    return 0;
}
