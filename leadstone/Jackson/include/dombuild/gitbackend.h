#ifndef DOMBUILD_GITBACKEND_H
#define DOMBUILD_GITBACKEND_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Git transport used for every remote DOMBuild acquires.
 *
 * "libgit2" links the pinned snapshot in dombuild/vendored/libgit2 and talks
 * the smart HTTP protocol in-process, so acquisition needs no git executable.
 * "git" is the portable fallback: it is selected by -DDOMBUILD_WITH_LIBGIT2=OFF,
 * by builds that resolve dependencies from third_party/ without a libgit2
 * snapshot, and by callers that set DOMBUILD_GIT_BACKEND=git.
 *
 * Explicit selection takes precedence over DOMBUILD_GIT_BACKEND. */

const char *dbld_git_backend(void);

/* Force a backend before the first Git operation. "libgit2" and "git" select
 * one explicitly; NULL keeps the default. Returns 0 on success, -1 for an
 * unknown or unavailable name. */
int dbld_git_select_backend(const char *name);

/* Fetch `revision` of `url` into `destination` as a detached checkout and copy
 * the resolved commit id into `commit` (at least 41 bytes). A revision may be a
 * branch, a tag, a full object id, or HEAD for the remote's default branch.
 * depth <= 0 requests full history; depth == 1 is the shallow clone acquisition
 * uses. When `submodules` is non-zero, a checked-in .gitmodules is initialised
 * and updated recursively, matching `git submodule update --init --recursive`.
 *
 * Returns 0 on success and -1 on failure with a message in `error`. */
int dbld_git_fetch(const char *url, const char *revision, const char *destination,
                   int depth, int submodules, char *commit, size_t commit_size,
                   char *error, size_t error_size);

/* Probe a remote the way `git ls-remote --exit-code URL HEAD` does: connect,
 * read the advertised references and report whether HEAD resolves. Returns 0
 * when the remote is reachable, -1 otherwise with a message in `error`. */
int dbld_git_remote_reachable(const char *url, char *error, size_t error_size);

/* `dombuild git` dispatcher. handled = 0 means the argv is not a Git command.
 *   dombuild git backend
 *   dombuild git fetch --url URL --revision REV --destination DIR
 *                      [--depth N] [--submodules|--no-submodules]
 *   dombuild git ls-remote URL
 * `fetch` prints the resolved commit id on stdout. */
int dbld_git_cli(int argc, char **argv, int *handled);

#ifdef __cplusplus
}
#endif
#endif
