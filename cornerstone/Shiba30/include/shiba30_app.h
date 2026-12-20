#ifndef SHIBA30_APP_H
#define SHIBA30_APP_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Return one on success, setting *size to the bytes read (zero at EOF).
 * A read may return fewer bytes than capacity. Return zero on error. */
typedef int (*sh_app_read)(void *user, void *data, size_t capacity, size_t *size);

/* Return one after accepting all size bytes, or zero on error. Data may
 * contain NUL bytes and is borrowed only for the duration of the call. */
typedef int (*sh_app_write)(void *user, const void *data, size_t size);

typedef struct {
    sh_app_read read_stdin;
    void *stdin_user;
    sh_app_write write_stdout;
    void *stdout_user;
    sh_app_write write_stderr;
    void *stderr_user;
} sh_app_io;

/* Run the shiba CLI synchronously, with conventional argc/argv (argv[0]
 * is ignored). Loads Shiba30.yaml from the working directory if present,
 * unless --config or --no-config is supplied. Return 0 on success or 1 on error.
 * The caller retains ownership of all arguments and callback state. A missing input/output
 * callback fails if needed; a missing stderr callback discards diagnostics.
 * A NULL io is equivalent to supplying no callbacks. */
int sh_app_run(int argc, const char *const *argv, const sh_app_io *io);

#ifdef __cplusplus
}
#endif

#endif
