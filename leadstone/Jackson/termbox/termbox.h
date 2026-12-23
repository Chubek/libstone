#ifndef DOMBUILD_TERMBOX_H
#define DOMBUILD_TERMBOX_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Trailer: magic[8], three LE64 lengths, name[128], backend[8],
 * SHA-256[32] over all three payloads and preceding trailer bytes.
 * No native structs are serialized. Functions return 0 or -1.
 * Bundle read requires a private, empty destination directory. */
#define TB_TRAILER_SIZE 200
#define TB_LIMIT ((uint64_t)4 * 1024 * 1024 * 1024)
int tb_bundle_write(const char *runtime, const char *output, const char *name,
                    const char *backend, const char *payloads[3]);
int tb_bundle_read(const char *executable, const char *directory,
                   char name[128], char backend[8]);
int tb_elf_check(const char *path);
/* Borrowed arguments. Caller owns reply. Return 0 or -1, diagnostic in reply. */
int tb_request(const char *url, const char *request, char *reply, size_t capacity);
/* Main-thread-only subprocess runner. Borrows argv/TTY, restores TTY modes,
 * forwards termination signals, returns child exit status or 128+signal. */
int tb_run(char *const argv[]);
#ifdef __cplusplus
}
#endif
#endif
