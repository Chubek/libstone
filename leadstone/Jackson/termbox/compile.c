#include "termbox.h"
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void put64(unsigned char *p, uint64_t n) {
    for (int i = 0; i < 8; ++i) { p[i] = n & 255; n >>= 8; }
}
static uint64_t get64(const unsigned char *p) {
    uint64_t n = 0;
    for (int i = 7; i >= 0; --i) n = (n << 8) | p[i];
    return n;
}
static int transfer(FILE *in, FILE *out, uint64_t size, EVP_MD_CTX *hash) {
    unsigned char buffer[65536];
    while (size) {
        size_t n = size < sizeof buffer ? (size_t)size : sizeof buffer;
        if (fread(buffer, 1, n, in) != n || fwrite(buffer, 1, n, out) != n ||
            (hash && EVP_DigestUpdate(hash, buffer, n) != 1)) return -1;
        size -= n;
    }
    return 0;
}
static int component(const char *p) {
    size_t n = strlen(p);
    if (!n || n > 127 || !strcmp(p, ".") || !strcmp(p, "..")) return 0;
    for (; *p; ++p) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
        (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.')) return 0;
    return 1;
}
static int valid_backend(const char *p) {
    return !strcmp(p, "vm") || !strcmp(p, "c") || !strcmp(p, "native");
}
int tb_bundle_write(const char *runtime, const char *output, const char *name,
                    const char *backend, const char *payloads[3]) {
    if (!component(name) || !valid_backend(backend) || tb_elf_check(runtime)) return -1;
    unsigned char trailer[TB_TRAILER_SIZE] = "TRMBOX01";
    memcpy(trailer + 32, name, strlen(name));
    memcpy(trailer + 160, backend, strlen(backend));
    FILE *out = fopen(output, "wbx"), *in = NULL;
    EVP_MD_CTX *hash = EVP_MD_CTX_new();
    int rc = -1;
    if (!out || !hash || EVP_DigestInit_ex(hash, EVP_sha256(), NULL) != 1) goto done;
    for (int i = -1; i < 3; ++i) {
        struct stat st;
        in = fopen(i < 0 ? runtime : payloads[i], "rb");
        if (!in || fstat(fileno(in), &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
            (uint64_t)st.st_size > TB_LIMIT) goto done;
        if (i >= 0) put64(trailer + 8 + i * 8, (uint64_t)st.st_size);
        if (transfer(in, out, (uint64_t)st.st_size, i < 0 ? NULL : hash)) goto done;
        fclose(in); in = NULL;
    }
    unsigned length;
    if (EVP_DigestUpdate(hash, trailer, 168) != 1 ||
        EVP_DigestFinal_ex(hash, trailer + 168, &length) != 1 || length != 32 ||
        fwrite(trailer, 1, sizeof trailer, out) != sizeof trailer || fflush(out) ||
        fchmod(fileno(out), 0755) || fsync(fileno(out))) goto done;
    rc = 0;
done:
    if (in) fclose(in);
    if (out && fclose(out)) rc = -1;
    if (rc && out) unlink(output);
    EVP_MD_CTX_free(hash);
    return rc;
}
int tb_bundle_read(const char *executable, const char *directory,
                   char name[128], char backend[8]) {
    const char *files[] = { "root.tar.gz", "inline", "window" };
    unsigned char trailer[TB_TRAILER_SIZE], digest[32];
    FILE *in = fopen(executable, "rb"), *out = NULL;
    EVP_MD_CTX *hash = EVP_MD_CTX_new();
    int rc = -1, created = 0;
    char path[4096];
    // The bundle is a runtime ELF plus payloads; refuse anything that is not
    // an ELF before trusting trailer-derived offsets.
    char magic[4];
    if (!in || !hash || fread(magic, 1, sizeof magic, in) != sizeof magic ||
        memcmp(magic, "\177ELF", 4) || fseeko(in, 0, SEEK_END)) goto done;
    off_t end = ftello(in);
    if (end < TB_TRAILER_SIZE || fseeko(in, end - TB_TRAILER_SIZE, SEEK_SET) ||
        fread(trailer, 1, sizeof trailer, in) != sizeof trailer ||
        memcmp(trailer, "TRMBOX01", 8) || trailer[159] || trailer[167]) goto done;
    memcpy(name, trailer + 32, 128); memcpy(backend, trailer + 160, 8);
    if (!component(name) || !valid_backend(backend)) goto done;
    uint64_t total = 0, lengths[3];
    for (int i = 0; i < 3; ++i) {
        lengths[i] = get64(trailer + 8 + i * 8);
        if (!lengths[i] || lengths[i] > TB_LIMIT) goto done;
        total += lengths[i];
    }
    if (total >= (uint64_t)(end - TB_TRAILER_SIZE) ||
        fseeko(in, end - TB_TRAILER_SIZE - (off_t)total, SEEK_SET) ||
        EVP_DigestInit_ex(hash, EVP_sha256(), NULL) != 1) goto done;
    for (int i = 0; i < 3; ++i) {
        int n = snprintf(path, sizeof path, "%s/%s", directory, files[i]);
        if (n < 0 || (size_t)n >= sizeof path) goto done;
        out = fopen(path, "wbx");
        if (!out) goto done;
        ++created;
        if (transfer(in, out, lengths[i], hash) || fchmod(fileno(out), i ? 0700 : 0600)) goto done;
        int status = fclose(out); out = NULL;
        if (status) goto done;
    }
    unsigned length;
    if (EVP_DigestUpdate(hash, trailer, 168) != 1 ||
        EVP_DigestFinal_ex(hash, digest, &length) != 1 || length != 32 ||
        memcmp(digest, trailer + 168, 32)) goto done;
    rc = 0;
done:
    if (out) fclose(out);
    if (in) fclose(in);
    EVP_MD_CTX_free(hash);
    if (rc) for (int i = 0; i < created; ++i) {
        int n = snprintf(path, sizeof path, "%s/%s", directory, files[i]);
        if (n > 0 && (size_t)n < sizeof path) unlink(path);
    }
    return rc;
}
