#ifndef TYPUS_BRIDGE_H
#define TYPUS_BRIDGE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Execute the Python CLI. Unused arguments must be empty strings.
 * Returns its exit status, or -1 for a bridge error. */
int typus_run(const char *script, const char *command, const char *book,
              const char *arg1, const char *arg2);

/* Combined stdout/stderr from the last call in this thread. Borrowed until
 * the next typus_run in this thread; never NULL. */
const char *typus_output(void);

#ifdef __cplusplus
}
#endif
#endif
