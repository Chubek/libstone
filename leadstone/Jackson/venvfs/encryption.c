#include "dombuild/service_internal.h"
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <limits.h>
#include <sys/stat.h>

/* DBLDENC1 | nonce[12] | ciphertext | GCM tag[16]. Decryption publishes
 * plaintext only after authentication, using a temporary sibling file. */
int dbld_seal(dbld_store *s, const char *input, const char *output, const char *hex, int decrypt) {
    unsigned char key[32], nonce[12], tag[16];
    if (!hex || strlen(hex) != 64) return dbld_fail(s, "encryption key requires 64 hexadecimal digits");
    for (unsigned i = 0; i < 32; ++i) {
        unsigned value; char digits[3] = {hex[i * 2], hex[i * 2 + 1], 0};
        if (strspn(digits, "0123456789abcdefABCDEF") != 2 || sscanf(digits, "%x", &value) != 1) return dbld_fail(s, "invalid encryption key");
        key[i] = (unsigned char)value;
    }
    FILE *in = fopen(input, "rb");
    if (!in) { OPENSSL_cleanse(key, sizeof key); return dbld_fail(s, "cannot open encryption input"); }
    char tmp[4096];
    if (snprintf(tmp, sizeof tmp, "%s.XXXXXX", output) >= (int)sizeof tmp) { fclose(in); return dbld_fail(s, "encryption path too long"); }
    int fd = mkstemp(tmp); FILE *out = fd >= 0 ? fdopen(fd, "wb") : NULL;
    if (!out) { if (fd >= 0) close(fd); fclose(in); OPENSSL_cleanse(key, sizeof key); return dbld_fail(s, "cannot create encryption output"); }
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new(); int rc = ctx ? 0 : -1;
    int64_t remaining = -1;
    if (decrypt) {
        char magic[8];
        struct stat st;
        if (stat(input, &st) || st.st_size < 36) rc = -1;
        else remaining = (int64_t)st.st_size - 36;
        if (!rc && (fread(magic, 1, 8, in) != 8 || memcmp(magic, "DBLDENC1", 8) || fread(nonce, 1, 12, in) != 12)) rc = -1;
    } else if (RAND_bytes(nonce, 12) != 1 || fwrite("DBLDENC1", 1, 8, out) != 8 || fwrite(nonce, 1, 12, out) != 12) rc = -1;
    if (!rc && EVP_CipherInit_ex(ctx, EVP_aes_256_gcm(), NULL, key, nonce, !decrypt) != 1) rc = -1;
    unsigned char buf[65536], encrypted[65552]; int len;
    while (!rc && (!decrypt || remaining > 0)) {
        size_t want = sizeof buf;
        if (decrypt && remaining < (int64_t)want) want = (size_t)remaining;
        size_t n = fread(buf, 1, want, in);
        if (!n) { if (decrypt || ferror(in)) rc = -1; break; }
        if (decrypt) remaining -= (int64_t)n;
        if (n > INT_MAX || EVP_CipherUpdate(ctx, encrypted, &len, buf, (int)n) != 1 || fwrite(encrypted, 1, (size_t)len, out) != (size_t)len) rc = -1;
    }
    if (!rc && decrypt && (fread(tag, 1, 16, in) != 16 || EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, tag) != 1)) rc = -1;
    if (!rc && (EVP_CipherFinal_ex(ctx, encrypted, &len) != 1 || fwrite(encrypted, 1, (size_t)len, out) != (size_t)len)) rc = -1;
    if (!rc && !decrypt && (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, tag) != 1 || fwrite(tag, 1, 16, out) != 16)) rc = -1;
    EVP_CIPHER_CTX_free(ctx); OPENSSL_cleanse(key, sizeof key); fclose(in);
    if (fclose(out)) rc = -1;
    if (!rc && rename(tmp, output)) rc = -1;
    if (rc) unlink(tmp);
    return rc ? dbld_fail(s, "encryption/authentication failed") : 0;
}
