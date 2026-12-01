#ifndef HEADSTONE_SMTLIB2_C_H
#define HEADSTONE_SMTLIB2_C_H

/* Optional C ABI for SMTLIB2.
 *
 * The C++ library remains header-only. To expose these symbols, compile the
 * single translation unit include/smtlib2/smtlib2_c.cpp once in the consuming
 * build and link it with the C or foreign-language caller. No prebuilt library,
 * subprocess or third-party dependency is required.
 *
 * Ownership: a smtlib2_session is caller-owned and must be released with
 * smtlib2_session_destroy. The strings returned by smtlib2_version,
 * smtlib2_responses and smtlib2_last_error are borrowed; they stay valid until
 * the next smtlib2_execute on that session or until the session is destroyed.
 * smtlib2_last_error returns NULL when the last execute succeeded.
 *
 * Status: 0 means success, 1 means an SMT-LIB or I/O/diagnostic error. On
 * error, smtlib2_responses still contains the replies emitted before the
 * failing command, and smtlib2_last_error holds the diagnostic text. An
 * exhausted resource is reported as an error here; it is never reported as a
 * sat or unsat answer. After (exit), further commands produce an error.
 */
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct smtlib2_session smtlib2_session;
typedef int smtlib2_status;

smtlib2_session *smtlib2_session_create(void);
void smtlib2_session_destroy(smtlib2_session *session);
int smtlib2_exited(const smtlib2_session *session);
const char *smtlib2_version(void);
smtlib2_status smtlib2_execute(smtlib2_session *session, const char *script);
const char *smtlib2_responses(const smtlib2_session *session);
const char *smtlib2_last_error(const smtlib2_session *session);

#ifdef __cplusplus
}
#endif
#endif
