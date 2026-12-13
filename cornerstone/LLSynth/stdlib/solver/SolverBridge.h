#ifndef LLSYNTH_SOLVER_BRIDGE_H
#define LLSYNTH_SOLVER_BRIDGE_H

#ifdef __cplusplus
extern "C" {
#endif

/* A request is a NUL-terminated UTF-8 SMT-LIB 2 script and a backend name.
 * The returned text and diagnostic are borrowed until the next run on the
 * calling thread. An empty diagnostic indicates success, including scripts
 * with no replies. On failure, run returns an empty string. */
const char *llsynth_solver_run(const char *script, const char *backend);
const char *llsynth_solver_error(void);

#ifdef __cplusplus
}
#endif

#endif
