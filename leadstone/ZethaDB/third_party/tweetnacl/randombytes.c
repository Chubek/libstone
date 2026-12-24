// OS-backed randombytes() implementation required by tweetnacl.
// tweetnacl.c declares `extern void randombytes(u8 *, u64);` and uses it
// for keypair generation; consumers must supply the symbol.
#include <stdio.h>
#include <stdlib.h>

#if defined(_WIN32)
#include <windows.h>
#include <wincrypt.h>
#endif

void randombytes(unsigned char *dst, unsigned long long n) {
#if defined(_WIN32)
    HCRYPTPROV prov = 0;
    if (!CryptAcquireContext(&prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        abort();
    }
    if (!CryptGenRandom(prov, (DWORD)n, dst)) {
        CryptReleaseContext(prov, 0);
        abort();
    }
    CryptReleaseContext(prov, 0);
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f) {
        abort();
    }
    if (fread(dst, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        abort();
    }
    fclose(f);
#endif
}
