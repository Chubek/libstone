/* gitbackend.c - Git transport for DOMBuild acquisition.
 *
 * One API, two interchangeable implementations. The default links the pinned
 * libgit2 snapshot in dombuild/vendored/libgit2 and speaks smart HTTP in
 * process: no git executable, no PATH lookup, no child process, and the same
 * object database, index and checkout rules on every host. The fallback
 * shells out to git(1) and exists so a build configured with
 * -DDOMBUILD_WITH_LIBGIT2=OFF keeps working unchanged.
 *
 * Callers see one behaviour either way:
 *   - `destination` becomes a non-bare repository with `revision` checked out
 *     on a detached HEAD;
 *   - the resolved commit id is reported back so DOMBuildPkg.lock can pin it;
 *   - a .gitmodules found at that revision is updated recursively.
 *
 * The composed-project driver validates its HTTPS manifest origins; this
 * lower-level service also accepts local repositories and other Git URLs. */

#include "dombuild/gitbackend.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef DBLD_HAVE_LIBGIT2
#include <git2.h>
#endif

#define DBLD_ERROR_MAX 1024

static int fail(char *error, size_t size, const char *format, ...) {
    if (error && size) {
        va_list args;
        va_start(args, format);
        vsnprintf(error, size, format, args);
        va_end(args);
    }
    return -1;
}

/* A revision is accepted only when it cannot be mistaken for an option and
 * carries no whitespace, so the value can never split an argv entry or inject
 * a flag into the fallback transport. */
static int valid_token(const char *value) {
    if (!value || !*value || value[0] == '-') return 0;
    for (const char *c = value; *c; ++c)
        if (*c <= ' ' || *c == 0x7f) return 0;
    return 1;
}

static int valid_url(const char *url) {
    return url && *url && url[0] != '-' && strncmp(url, "ext::", 5);
}

/* True for a full (SHA-1 or SHA-256) lowercase object id. */
static int hex_object_id(const char *value) {
#ifdef DBLD_HAVE_LIBGIT2
    size_t length = strlen(value);
    if (length != GIT_OID_HEXSZ) return 0;
#else
    size_t length = strlen(value);
    if (length != 40 && length != 64) return 0;
#endif
    for (size_t i = 0; i < length; ++i) {
        char c = value[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return 1;
}

/* ── backend selection ─────────────────────────────────────────────── */

enum { BACKEND_DEFAULT = 0, BACKEND_LIBGIT2 = 1, BACKEND_CLI = 2 };

static int backend_choice = BACKEND_DEFAULT;

int dbld_git_select_backend(const char *name) {
    if (!name || !*name) return 0;
    if (strcmp(name, "libgit2") == 0) {
#ifdef DBLD_HAVE_LIBGIT2
        backend_choice = BACKEND_LIBGIT2;
        return 0;
#else
        return -1;  /* requested a transport this build does not contain */
#endif
    }
    if (strcmp(name, "git") == 0) { backend_choice = BACKEND_CLI; return 0; }
    return -1;
}

/* The environment is consulted once, before the first operation, so a run
 * never mixes transports. An unknown or unavailable value is ignored and the
 * compiled-in default stands. */
static void backend_from_environment(void) {
    static int resolved;
    if (resolved) return;
    resolved = 1;
    if (backend_choice == BACKEND_DEFAULT)
        dbld_git_select_backend(getenv("DOMBUILD_GIT_BACKEND"));
}

static int using_libgit2(void) {
    backend_from_environment();
#ifdef DBLD_HAVE_LIBGIT2
    return backend_choice != BACKEND_CLI;
#else
    (void)backend_choice;
    return 0;
#endif
}

const char *dbld_git_backend(void) {
    backend_from_environment();
    switch (backend_choice) {
        case BACKEND_LIBGIT2: return "libgit2";
        case BACKEND_CLI: return "git";
        default: break;
    }
#ifdef DBLD_HAVE_LIBGIT2
    return "libgit2";
#else
    return "git";
#endif
}

#ifdef DBLD_HAVE_LIBGIT2
/* ── libgit2 transport ─────────────────────────────────────────────── */

static int libgit2_ready(void) {
    return git_libgit2_init() < 0 ? -1 : 0;
}

static int libgit2_error(char *error, size_t size, const char *what) {
    const git_error *last = git_error_last();
    if (last && last->message && *last->message)
        return fail(error, size, "%s: %s", what, last->message);
    return fail(error, size, "%s", what);
}

/* Sideband progress goes to stderr so a fetched pack reports the way git(1)
 * does without polluting the commit id the caller reads from stdout. */
static int transfer_progress(const git_indexer_progress *stats, void *payload) {
    (void)payload;
    if (stats && stats->received_bytes && stats->received_objects == stats->total_objects &&
        stats->indexed_objects == stats->total_objects)
        fprintf(stderr, "fetched %u object(s), %zu bytes\n", stats->received_objects,
                stats->received_bytes);
    return 0;
}

static const git_remote_callbacks TRANSFER_CALLBACKS = {
    .version = GIT_REMOTE_CALLBACKS_VERSION, .transfer_progress = transfer_progress
};

static const git_remote_head *find_head(const git_remote_head **heads, size_t count,
                                        const char *name) {
    for (size_t i = 0; i < count; ++i)
        if (heads[i]->name && strcmp(heads[i]->name, name) == 0) return heads[i];
    return NULL;
}

/* Build the refspec that fetches exactly one revision and the local ref it
 * lands in. Branches and tags resolve against the advertised references, so a
 * name the remote does not carry is reported before anything is downloaded; a
 * bare object id passes through, which is how a pinned DOMBuildPkg.lock commit
 * is fetched.
 *
 * The result parks under one private local ref before HEAD is detached. */
#define DBLD_GIT_FETCH_REF "refs/dombuild/fetched"

static int plan_refspec(git_remote *remote, const char *revision, char *spec, size_t spec_size,
                        char *local_ref, size_t local_ref_size, char *error, size_t error_size) {
    if (hex_object_id(revision)) {
        if (snprintf(spec, spec_size, "%s", revision) >= (int)spec_size)
            return fail(error, error_size, "revision is too long");
        /* A fetched object id has no local ref; the caller looks it up by id. */
        local_ref[0] = 0;
        return 0;
    }
    const git_remote_head **heads = NULL;
    size_t count = 0;
    if (git_remote_ls(&heads, &count, remote) < 0)
        return libgit2_error(error, error_size, "cannot list remote references");

    char full[1024];
    if (strcmp(revision, "HEAD") == 0) {
        git_buf branch = GIT_BUF_INIT;
        if (git_remote_default_branch(&branch, remote) < 0) {
            git_buf_dispose(&branch);
            return libgit2_error(error, error_size, "remote has no default branch");
        }
        snprintf(full, sizeof full, "%s", branch.ptr ? branch.ptr : "");
        git_buf_dispose(&branch);
    } else {
        if (!strncmp(revision, "refs/", 5))
            snprintf(full, sizeof full, "%s", revision);
        else snprintf(full, sizeof full, "refs/heads/%s", revision);
        if (strncmp(revision, "refs/", 5) && !find_head(heads, count, full))
            snprintf(full, sizeof full, "refs/tags/%s", revision);
    }
    if (!find_head(heads, count, full))
        return fail(error, error_size, "revision is not a branch, tag or object id: %s", revision);

    if (snprintf(local_ref, local_ref_size, "%s", DBLD_GIT_FETCH_REF) >= (int)local_ref_size ||
        snprintf(spec, spec_size, "+%s:%s", full, DBLD_GIT_FETCH_REF) >= (int)spec_size)
        return fail(error, error_size, "revision is too long");
    return 0;
}

struct submodule_payload {
    git_submodule_update_options options;
};

static int update_submodules(git_repository *, int, char *, size_t);

/* One entry of the superproject's index: clone if the submodule is missing and
 * check out the recorded commit, then recurse into its own submodules. */
static int update_one_submodule(git_submodule *submodule, const char *name, void *data) {
    (void)name;
    struct submodule_payload *payload = data;
    int rc = git_submodule_update(submodule, 1, &payload->options);
    git_repository *child = NULL;
    char error[1024];
    if (!rc) rc = git_submodule_open(&child, submodule);
    if (!rc) rc = update_submodules(child, payload->options.fetch_opts.depth, error, sizeof error);
    git_repository_free(child);
    return rc;
}

static int update_submodules(git_repository *repo, int depth, char *error, size_t error_size) {
    struct submodule_payload payload = { .options = GIT_SUBMODULE_UPDATE_OPTIONS_INIT };
    payload.options.version = GIT_SUBMODULE_UPDATE_OPTIONS_VERSION;
    payload.options.checkout_opts.version = GIT_CHECKOUT_OPTIONS_VERSION;
    payload.options.checkout_opts.checkout_strategy = GIT_CHECKOUT_SAFE;
    payload.options.fetch_opts.version = GIT_FETCH_OPTIONS_VERSION;
    payload.options.fetch_opts.depth = depth > 0 ? depth : GIT_FETCH_DEPTH_FULL;
    payload.options.fetch_opts.download_tags = GIT_REMOTE_DOWNLOAD_TAGS_NONE;
    payload.options.fetch_opts.callbacks = TRANSFER_CALLBACKS;
    payload.options.allow_fetch = 1;

    if (git_submodule_foreach(repo, update_one_submodule, &payload) < 0)
        return libgit2_error(error, error_size, "cannot update submodules");
    /* A repository without submodules simply visits nothing. */
    return 0;
}

static int libgit2_fetch(const char *url, const char *revision, const char *destination,
                         int depth, int submodules, char *commit, size_t commit_size,
                         char *error, size_t error_size) {
    if (libgit2_ready()) return fail(error, error_size, "libgit2 could not be initialised");

    git_repository *repo = NULL;
    git_remote *remote = NULL;
    git_fetch_options fetch = GIT_FETCH_OPTIONS_INIT;
    git_checkout_options checkout = GIT_CHECKOUT_OPTIONS_INIT;
    git_proxy_options proxy = GIT_PROXY_OPTIONS_INIT;
    git_remote_connect_options connect = GIT_REMOTE_CONNECT_OPTIONS_INIT;
    git_object *object = NULL;
    char spec[1200], local_ref[1024] = {0};
    git_oid oid;
    int rc = -1, connected = 0;

    /* A fresh, empty repository: the checkout below is the only content it
     * ever sees, which keeps acquisition independent of any prior state. */
    if (git_repository_init(&repo, destination, 0) < 0) {
        libgit2_error(error, error_size, "cannot initialise checkout");
        goto done;
    }

    /* Preserve origin for resolving relative URLs in .gitmodules. */
    if (git_remote_create(&remote, repo, "origin", url) < 0) {
        libgit2_error(error, error_size, "cannot create remote");
        goto done;
    }

    fetch.depth = depth > 0 ? depth : GIT_FETCH_DEPTH_FULL;
    fetch.download_tags = GIT_REMOTE_DOWNLOAD_TAGS_NONE;
    fetch.callbacks = TRANSFER_CALLBACKS;
    connect.version = GIT_REMOTE_CONNECT_OPTIONS_VERSION;
    connect.callbacks = TRANSFER_CALLBACKS;
    connect.proxy_opts = proxy;

    if (git_remote_connect_ext(remote, GIT_DIRECTION_FETCH, &connect) < 0) {
        libgit2_error(error, error_size, "cannot connect to remote");
        goto done;
    }
    connected = 1;

    if (plan_refspec(remote, revision, spec, sizeof spec, local_ref, sizeof local_ref,
                     error, error_size) < 0)
        goto done;

    {
        char *specs[1] = {spec};
        git_strarray refspecs;
        refspecs.strings = specs;
        refspecs.count = 1;
        if (git_remote_download(remote, &refspecs, &fetch) < 0) {
            libgit2_error(error, error_size, "cannot fetch revision");
            goto done;
        }
    }
    if (git_remote_update_tips(remote, &fetch.callbacks, GIT_REMOTE_UPDATE_FETCHHEAD,
                               GIT_REMOTE_DOWNLOAD_TAGS_NONE, "dombuild acquire") < 0) {
        libgit2_error(error, error_size, "cannot record fetched revision");
        goto done;
    }
    git_remote_disconnect(remote);
    connected = 0;

    if (*local_ref) {
        git_reference *reference = NULL;
        if (git_reference_lookup(&reference, repo, local_ref) < 0) {
            libgit2_error(error, error_size, "fetched revision is not in the object store");
            goto done;
        }
        oid = *git_reference_target(reference);
        git_reference_free(reference);
    } else if (git_oid_fromstr(&oid, revision) < 0) {
        fail(error, error_size, "invalid object id: %s", revision);
        goto done;
    }

    git_object *fetched = NULL;
    if (git_object_lookup(&fetched, repo, &oid, GIT_OBJECT_ANY) < 0) {
        libgit2_error(error, error_size, "fetched revision is not a commit");
        goto done;
    }
    int peeled = git_object_peel(&object, fetched, GIT_OBJECT_COMMIT);
    git_object_free(fetched);
    if (peeled < 0) {
        libgit2_error(error, error_size, "cannot resolve revision to a commit");
        goto done;
    }
    oid = *git_object_id(object);

    checkout.checkout_strategy = GIT_CHECKOUT_SAFE | GIT_CHECKOUT_RECREATE_MISSING;
    if (git_checkout_tree(repo, object, &checkout) < 0) {
        libgit2_error(error, error_size, "cannot check out revision");
        goto done;
    }
    if (git_repository_set_head_detached(repo, &oid) < 0) {
        libgit2_error(error, error_size, "cannot detach HEAD");
        goto done;
    }

    /* A tree without .gitmodules simply visits nothing, so the presence of a
     * submodule file needs no separate probe here. */
    if (submodules && update_submodules(repo, depth, error, error_size) < 0) goto done;

    if (commit && commit_size)
        git_oid_tostr(commit, commit_size, &oid);
    rc = 0;

done:
    if (connected) git_remote_disconnect(remote);
    git_object_free(object);
    git_remote_free(remote);
    git_repository_free(repo);
    git_libgit2_shutdown();
    return rc;
}

static int libgit2_reachable(const char *url, char *error, size_t error_size) {
    if (libgit2_ready()) return fail(error, error_size, "libgit2 could not be initialised");
    git_remote *remote = NULL;
    git_proxy_options proxy = GIT_PROXY_OPTIONS_INIT;
    const git_remote_head **heads = NULL;
    size_t count = 0;
    int rc = -1;

    git_remote_connect_options connect = GIT_REMOTE_CONNECT_OPTIONS_INIT;
    connect.version = GIT_REMOTE_CONNECT_OPTIONS_VERSION;
    connect.callbacks = TRANSFER_CALLBACKS;
    connect.proxy_opts = proxy;

    /* Detached remote: listing references needs no repository on disk. */
    if (git_remote_create_anonymous(&remote, NULL, url) < 0) {
        libgit2_error(error, error_size, "cannot create remote");
        goto done;
    }
    if (git_remote_connect_ext(remote, GIT_DIRECTION_FETCH, &connect) < 0) {
        libgit2_error(error, error_size, "cannot connect to remote");
        goto done;
    }
    if (git_remote_ls(&heads, &count, remote) < 0) {
        libgit2_error(error, error_size, "cannot list remote references");
        goto done;
    }
    /* `git ls-remote --exit-code URL HEAD` succeeds only when the remote
     * resolves HEAD, so an empty advertisement is reported as unreachable. */
    if (!find_head(heads, count, "HEAD"))
        fail(error, error_size, "remote does not advertise HEAD");
    else rc = 0;

done:
    git_remote_free(remote);
    git_libgit2_shutdown();
    return rc;
}
#endif /* DBLD_HAVE_LIBGIT2 */

/* ── git(1) fallback ───────────────────────────────────────────────── */

/* Always compiled, including in a libgit2 build, so `--backend git` and
 * DOMBUILD_GIT_BACKEND=git are a real opt-out rather than a rebuild. */
static int spawn(char *const argv[], int quiet) {
    if (!quiet) {
        fputs("+", stderr);
        for (int i = 0; argv[i]; ++i) fprintf(stderr, " %s", argv[i]);
        fputc('\n', stderr);
    }
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (!pid) {
        dup2(STDERR_FILENO, STDOUT_FILENO);
        execvp("git", argv);
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return -1;
    return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
}

/* Capture the first line of a git command's stdout, which is how the resolved
 * commit id is read back without a working tree. */
static int spawn_capture(char *const argv[], char *out, size_t size) {
    int pipefd[2];
    if (pipe(pipefd) < 0) return -1;
    pid_t pid = fork();
    if (pid < 0) { close(pipefd[0]); close(pipefd[1]); return -1; }
    if (!pid) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        execvp("git", argv);
        _exit(127);
    }
    close(pipefd[1]);
    size_t used = 0;
    while (used + 1 < size) {
        ssize_t n = read(pipefd[0], out + used, size - used - 1);
        if (n <= 0) break;
        used += (size_t)n;
    }
    out[used] = 0;
    close(pipefd[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return -1;
    if (!(WIFEXITED(status) && WEXITSTATUS(status) == 0)) return -1;
    out[strcspn(out, "\r\n")] = 0;
    return 0;
}

static int cli_fetch(const char *url, const char *revision, const char *destination,
                     int depth, int submodules, char *commit, size_t commit_size,
                     char *error, size_t error_size) {
    char *init[] = {"git", "init", "-q", (char *)destination, NULL};
    if (spawn(init, 1)) return fail(error, error_size, "git init failed: %s", destination);
    char *add[] = {"git", "-C", (char *)destination, "remote", "add", "origin", (char *)url, NULL};
    if (spawn(add, 1)) return fail(error, error_size, "git remote add failed: %s", url);

    char depth_text[16];
    char *fetch[10];
    int count = 0;
    fetch[count++] = "git";
    fetch[count++] = "-C";
    fetch[count++] = (char *)destination;
    fetch[count++] = "fetch";
    /* A shallow fetch is the default for acquisition; the flag is omitted for
     * full history so the two forms stay distinguishable to the reader. */
    if (depth > 0) {
        snprintf(depth_text, sizeof depth_text, "%d", depth);
        fetch[count++] = "--depth";
        fetch[count++] = depth_text;
    }
    fetch[count++] = "origin";
    fetch[count++] = (char *)revision;
    fetch[count] = NULL;
    if (spawn(fetch, 0)) return fail(error, error_size, "git fetch failed: %s", revision);

    char *checkout[] = {"git", "-C", (char *)destination, "checkout", "-q", "--detach",
                        "FETCH_HEAD", NULL};
    if (spawn(checkout, 1)) return fail(error, error_size, "git checkout failed: %s", revision);

    char resolved[80] = {0};
    char *revparse[] = {"git", "-C", (char *)destination, "rev-parse", "HEAD", NULL};
    if (spawn_capture(revparse, resolved, sizeof resolved) || !*resolved)
        return fail(error, error_size, "git rev-parse failed: %s", destination);
    if (commit && commit_size) snprintf(commit, commit_size, "%s", resolved);

    if (submodules) {
        char marker[4096];
        snprintf(marker, sizeof marker, "%s/.gitmodules", destination);
        FILE *probe = fopen(marker, "r");
        if (probe) {
            fclose(probe);
            char *update[] = {"git", "-C", (char *)destination, "submodule", "update",
                              "--init", "--recursive", NULL, NULL, NULL};
            if (depth > 0) {
                update[7] = "--depth";
                update[8] = depth_text;
            }
            if (spawn(update, 0)) return fail(error, error_size, "git submodule update failed");
        }
    }
    return 0;
}

static int cli_reachable(const char *url, char *error, size_t error_size) {
    char *argv[] = {"git", "ls-remote", "--exit-code", "--quiet", (char *)url, "HEAD", NULL};
    if (spawn(argv, 1)) return fail(error, error_size, "git ls-remote failed: %s", url);
    return 0;
}

/* ── dispatch ──────────────────────────────────────────────────────── */

int dbld_git_fetch(const char *url, const char *revision, const char *destination,
                   int depth, int submodules, char *commit, size_t commit_size,
                   char *error, size_t error_size) {
    if (error && error_size) error[0] = 0;
    if (!valid_url(url)) return fail(error, error_size, "git source requires a URL or repository path");
    if (!valid_token(revision)) return fail(error, error_size, "git source requires a revision");
    if (!destination || !*destination) return fail(error, error_size, "git source requires a destination");
    if (depth < 0 || (commit && commit_size < 41))
        return fail(error, error_size, "invalid depth or commit buffer capacity");
    if (commit && commit_size) commit[0] = 0;

#ifdef DBLD_HAVE_LIBGIT2
    if (using_libgit2())
        return libgit2_fetch(url, revision, destination, depth, submodules, commit,
                             commit_size, error, error_size);
#endif
    return cli_fetch(url, revision, destination, depth, submodules, commit, commit_size,
                     error, error_size);
}

int dbld_git_remote_reachable(const char *url, char *error, size_t error_size) {
    if (error && error_size) error[0] = 0;
    if (!valid_url(url)) return fail(error, error_size, "git source requires a URL or repository path");
#ifdef DBLD_HAVE_LIBGIT2
    if (using_libgit2()) return libgit2_reachable(url, error, error_size);
#endif
    return cli_reachable(url, error, error_size);
}

/* ── `dombuild git ...` ────────────────────────────────────────────── */

static void git_usage(void) {
    fputs("DOMBuild Git transport\n"
          "  git backend\n"
          "  git fetch --url URL --revision REV --destination DIR\n"
          "             [--depth N] [--submodules|--no-submodules]\n"
          "  git ls-remote URL\n"
          "Options: --backend NAME (libgit2|git; default: auto)\n", stderr);
}

int dbld_git_cli(int argc, char **argv, int *handled) {
    if (handled) *handled = 0;
    if (argc < 2 || strcmp(argv[1], "git") != 0) return 0;
    if (handled) *handled = 1;
    if (argc < 3) { git_usage(); return 2; }

    const char *sub = argv[2];
    const char *url = NULL, *revision = "HEAD", *destination = NULL;
    int depth = 1, submodules = 1;
    for (int i = 3; i < argc; ++i) {
        const char *flag = argv[i];
        if (strcmp(flag, "--help") == 0) { git_usage(); return 0; }
        if (strcmp(flag, "--backend") == 0) {
            if (++i == argc) { git_usage(); return 2; }
            if (dbld_git_select_backend(argv[i])) {
                fprintf(stderr, "DOMBuild: git backend %s is not available in this build\n", argv[i]);
                return 2;
            }
            continue;
        }
        if (strcmp(flag, "--submodules") == 0) submodules = 1;
        else if (strcmp(flag, "--no-submodules") == 0) submodules = 0;
        else if (strcmp(flag, "--depth") == 0) {
            if (++i == argc) { git_usage(); return 2; }
            char *end;
            long value = strtol(argv[i], &end, 10);
            if (end == argv[i] || *end || value < 0 || value > 1000000) { git_usage(); return 2; }
            depth = (int)value;
        } else if (strcmp(flag, "--url") == 0 || strcmp(flag, "--revision") == 0 ||
                   strcmp(flag, "--destination") == 0) {
            if (++i == argc) { git_usage(); return 2; }
            if (strcmp(flag, "--url") == 0) url = argv[i];
            else if (strcmp(flag, "--revision") == 0) revision = argv[i];
            else destination = argv[i];
        } else if (!url && strcmp(sub, "ls-remote") == 0 && flag[0] != '-') {
            url = flag;  /* positional URL for ls-remote */
        } else { git_usage(); return 2; }
    }

    if (strcmp(sub, "backend") == 0) {
        printf("%s\n", dbld_git_backend());
        return 0;
    }

    char error[DBLD_ERROR_MAX], commit[80];
    if (strcmp(sub, "ls-remote") == 0) {
        if (!url) { git_usage(); return 2; }
        if (dbld_git_remote_reachable(url, error, sizeof error)) {
            fprintf(stderr, "DOMBuild: %s\n", error);
            return 1;
        }
        printf("ok %s\n", url);
        return 0;
    }
    if (strcmp(sub, "fetch") != 0) { git_usage(); return 2; }
    if (!url || !destination) { git_usage(); return 2; }
    if (dbld_git_fetch(url, revision, destination, depth, submodules, commit, sizeof commit,
                       error, sizeof error)) {
        fprintf(stderr, "DOMBuild: %s\n", error);
        return 1;
    }
    printf("%s\n", commit);
    return 0;
}
