#include "dombuild/service_internal.h"
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* Optional LXC / QEMU isolation for VenvFS environments.
 *
 * Backends: "rootfs" (default, plain directory + fork/exec),
 * "lxc" (OS container via liblxc, optionally a VM-like container),
 * "qemu"/"vm"/"qemu-user" (user-mode VM execution via qemu-$arch).
 *
 * liblxc is loaded at runtime with dlopen so the services library builds
 * and runs with or without LXC development headers. When liblxc is absent
 * the implementation falls back to the lxc-* CLI tools, then to a clear
 * diagnostic. No daemon or privileged helper is bundled; start/stop/attach
 * report the underlying tool's failure verbatim. */

int dbld_env_valid_backend(const char *backend) {
    if (!backend) return -1;
    if (!strcmp(backend, "rootfs") || !strcmp(backend, "lxc") ||
        !strcmp(backend, "qemu") || !strcmp(backend, "vm") ||
        !strcmp(backend, "qemu-user")) return 0;
    return -1;
}

static const char *canonical_backend(const char *backend) {
    if (!backend || !*backend) return "rootfs";
    if (!strcmp(backend, "vm")) return "qemu";
    if (!strcmp(backend, "qemu-user")) return "qemu";
    return backend;
}

int dbld_env_lxc_name(const char *env, char *out, size_t capacity) {
    /* LXC container names: [A-Za-z0-9_.-]. Map '+' (legal in env names)
     * to '-' and prefix to avoid collisions with user containers. */
    if (!env || !out || capacity < 8) return -1;
    char clean[128];
    size_t n = 0;
    for (const char *p = env; *p && n + 1 < sizeof clean; ++p)
        clean[n++] = *p == '+' ? '-' : *p;
    clean[n] = 0;
    int written = snprintf(out, capacity, "dbld-%s", clean);
    return written < 0 || (size_t)written >= capacity ? -1 : 0;
}

int dbld_env_backend_path(dbld_store *s, const char *env, char *out, size_t capacity) {
    if (dbld_env_check_path(s, env)) return -1;
    char rel[256];
    snprintf(rel, sizeof rel, "envs/%s/backend", env);
    return dbld_join(s, out, capacity, s->root, rel);
}

int dbld_env_backend(dbld_store *s, const char *env, char *out, size_t capacity) {
    if (!out || !capacity) return dbld_fail(s, "backend output required");
    if (dbld_env_check_path(s, env) || dbld_env_exists(s, env)) return -1;
    sqlite3_stmt *q = NULL;
    int rc = -1;
    if (sqlite3_prepare_v2(s->db, "SELECT backend FROM environments WHERE name=?", -1, &q, NULL) != SQLITE_OK)
        return dbld_fail(s, "environment backend query failed");
    sqlite3_bind_text(q, 1, env, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(q) == SQLITE_ROW) {
        const char *value = (const char *)sqlite3_column_text(q, 0);
        if (!value) value = "rootfs";
        if (strlen(value) >= capacity) rc = dbld_fail(s, "backend name too long");
        else { strcpy(out, value); rc = 0; }
    } else rc = dbld_fail(s, "environment not found: %s", env);
    sqlite3_finalize(q);
    return rc;
}

int dbld_env_set_backend(dbld_store *s, const char *env, const char *backend) {
    if (dbld_env_check_path(s, env) || dbld_env_exists(s, env)) return -1;
    if (dbld_env_valid_backend(backend)) return dbld_fail(s, "unknown backend '%s' (expected rootfs, lxc, qemu)", backend ? backend : "");
    backend = canonical_backend(backend);
    char status[64];
    if (!strcmp(backend, "lxc") && !dbld_env_status(s, env, status, sizeof status) &&
        strcmp(status, "stopped") && strcmp(status, "rootfs") && strcmp(status, "lxc-unavailable"))
        return dbld_fail(s, "stop the container before changing its backend");
    if (dbld_lock(s)) return -1;
    sqlite3_stmt *q = NULL;
    int rc = sqlite3_prepare_v2(s->db, "UPDATE environments SET backend=? WHERE name=?", -1, &q, NULL) == SQLITE_OK ? 0 : -1;
    if (!rc) {
        sqlite3_bind_text(q, 1, backend, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(q, 2, env, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(q) != SQLITE_DONE || !sqlite3_changes(s->db))
            rc = dbld_fail(s, "environment backend update failed");
    }
    sqlite3_finalize(q);
    char hint[4096];
    if (!rc && !dbld_env_backend_path(s, env, hint, sizeof hint)) {
        FILE *out = fopen(hint, "w");
        if (!out) rc = dbld_fail(s, "cannot record environment backend");
        else {
            if (fprintf(out, "%s\n", backend) < 0) rc = dbld_fail(s, "cannot record environment backend");
            if (fclose(out)) rc = dbld_fail(s, "cannot record environment backend");
        }
    }
    dbld_unlock(s);
    return rc;
}

/* ── runtime availability probes ─────────────────────────────── */

static int have_executable(const char *name) {
    const char *path = getenv("PATH");
    if (!path) path = "/usr/bin:/bin:/usr/local/bin";
    char candidate[4096];
    const char *p = path;
    while (*p) {
        const char *end = strchr(p, ':');
        size_t n = end ? (size_t)(end - p) : strlen(p);
        if (n && n + strlen(name) + 2 < sizeof candidate) {
            memcpy(candidate, p, n);
            candidate[n] = '/';
            strcpy(candidate + n + 1, name);
            if (!access(candidate, X_OK)) return 1;
        }
        if (!end) break;
        p = end + 1;
    }
    return 0;
}

static void *lxc_handle(void) {
    static void *handle;
    static int probed;
    if (!probed) {
        probed = 1;
        const char *candidates[] = {"liblxc.so.1", "liblxc.so", NULL};
        for (size_t i = 0; !handle && candidates[i]; ++i)
            handle = dlopen(candidates[i], RTLD_NOW | RTLD_LOCAL);
    }
    return handle;
}

int dbld_lxc_available(void) {
    if (lxc_handle() && dlsym(lxc_handle(), "lxc_container_new")) return 1;
    if (have_executable("lxc-attach") && have_executable("lxc-start") && have_executable("lxc-stop") && have_executable("lxc-info")) return 1;
    return 0;
}

int dbld_qemu_available(void) {
    return have_executable("qemu-x86_64") || have_executable("qemu-aarch64") || have_executable("qemu-system-x86_64");
}

/* ── helpers ─────────────────────────────────────────────────── */

static int run_tool(dbld_store *s, char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return dbld_fail(s, "fork container tool failed");
    if (!pid) { execvp(argv[0], argv); _exit(127); }
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return dbld_fail(s, "wait container tool failed");
    if (WIFEXITED(status) && !WEXITSTATUS(status)) return 0;
    return dbld_fail(s, "container tool '%s' failed (%d)", argv[0], WIFEXITED(status) ? WEXITSTATUS(status) : 128);
}

int dbld_env_lxc_config(dbld_store *s, const char *env, char *out, size_t capacity) {
    char root[4096], container[160], config[4096];
    if (dbld_env_root(s, env, root, sizeof root)) return -1;
    if (dbld_env_lxc_name(env, container, sizeof container)) return dbld_fail(s, "container name too long");
    char rel[256];
    snprintf(rel, sizeof rel, "envs/%s/lxc.conf", env);
    if (dbld_join(s, config, sizeof config, s->root, rel)) return -1;
    if (out) {
        if (strlen(config) >= capacity) return dbld_fail(s, "container config path too long");
        strcpy(out, config);
    }
    FILE *f = fopen(config, "w");
    if (!f) return dbld_fail(s, "cannot write container config");
    /* Minimal unprivileged-friendly config: rootfs bind, proc/sys/dev,
     * isolated uts/ipc/pid, host network shared by default. Privileged
     * drops (lxc.cap.drop) keep the container least-authority. */
    int rc = fprintf(f,
        "# Generated by DOMBuild VenvFS for environment '%s'.\n"
        "# Regenerate with: dombuild env start %s\n"
        "lxc.uts.name = %s\n"
        "lxc.rootfs.path = dir:%s\n"
        "lxc.mount.auto = proc sys cgroup\n"
        "lxc.mount.entry = proc proc proc nodev,noexec,nosuid 0 0\n"
        "lxc.cap.drop = sys_module sys_rawio sys_boot sys_time\n"
        "lxc.signal.halt = SIGPWR\n"
        "lxc.signal.reboot = SIGINT\n",
        env, env, container, root) < 0 ? -1 : 0;
    if (fclose(f)) rc = -1;
    return rc ? dbld_fail(s, "cannot write container config") : 0;
}

static int lxc_is_running_cli(const char *container) {
    /* lxc-info -n NAME -s prints "State: RUNNING/STOPPED". */
    int pipefd[2];
    if (pipe(pipefd)) return 0;
    pid_t pid = fork();
    if (pid < 0) { close(pipefd[0]); close(pipefd[1]); return 0; }
    if (!pid) {
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[0]); close(pipefd[1]);
        execlp("lxc-info", "lxc-info", "-n", container, "-s", (char *)NULL);
        _exit(127);
    }
    close(pipefd[1]);
    char buf[512];
    ssize_t total = 0, n;
    while ((n = read(pipefd[0], buf + total, sizeof buf - 1 - (size_t)total)) > 0) {
        total += n;
        if (total >= (ssize_t)sizeof buf - 1) break;
    }
    close(pipefd[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) break;
    if (total <= 0 || !(WIFEXITED(status) && !WEXITSTATUS(status))) return 0;
    buf[total] = 0;
    return strstr(buf, "RUNNING") != NULL;
}

/* liblxc ABI surface, resolved at runtime to avoid a build-time dep. */
struct lxc_container {
    const char *name;
    int (*is_running)(struct lxc_container *);
    int (*start)(struct lxc_container *, int, char *const[]);
    int (*stop)(struct lxc_container *);
    int (*wait)(struct lxc_container *, const char *, int);
    void (*want_close)(struct lxc_container *);
};

static struct lxc_container *lxc_open(const char *container, const char *configdir) {
    void *handle = lxc_handle();
    if (!handle) return NULL;
    struct lxc_container *(*create)(const char *, const char *);
    *(void **)(&create) = dlsym(handle, "lxc_container_new");
    if (!create) return NULL;
    return create(container, configdir);
}

static int lxc_running_api(const char *container, const char *configdir) {
    struct lxc_container *c = lxc_open(container, configdir);
    if (!c) return -1;
    int running = c->is_running ? c->is_running(c) : 0;
    if (c->want_close) c->want_close(c);
    return running;
}

/* ── lifecycle ───────────────────────────────────────────────── */

int dbld_env_status(dbld_store *s, const char *env, char *out, size_t capacity) {
    char backend[32];
    if (dbld_env_backend(s, env, backend, sizeof backend)) return -1;
    const char *status = backend;
    if (!strcmp(backend, "lxc")) {
        char container[160], config[4096], configdir[4096];
        if (dbld_env_lxc_name(env, container, sizeof container)) return -1;
        if (dbld_env_lxc_config(s, env, config, sizeof config)) return -1;
        strcpy(configdir, config);
        *strrchr(configdir, '/') = 0;
        int running = -1;
        if (lxc_handle()) running = lxc_running_api(container, configdir);
        if (running < 0) {
            if (!have_executable("lxc-info")) status = dbld_lxc_available() ? "stopped" : "lxc-unavailable";
            else status = lxc_is_running_cli(container) ? "running" : "stopped";
        } else status = running ? "running" : "stopped";
    } else if (!strcmp(backend, "qemu")) {
        status = dbld_qemu_available() ? "qemu-ready" : "qemu-unavailable";
    }
    if (!out) return 0;
    if (strlen(status) + 1 > capacity) return dbld_fail(s, "status output too small");
    strcpy(out, status);
    return 0;
}

int dbld_env_start(dbld_store *s, const char *env) {
    char backend[32];
    if (dbld_env_backend(s, env, backend, sizeof backend)) return -1;
    if (!strcmp(backend, "rootfs")) return dbld_fail(s, "environment '%s' uses the rootfs backend (no container to start)", env);
    if (!strcmp(backend, "qemu"))
        return dbld_qemu_available() ? dbld_fail(s, "qemu backend is execution-only: use 'env exec %s -- COMMAND'", env)
                                     : dbld_fail(s, "qemu user-mode binary not found (install qemu-user)");
    char container[160], config[4096], configdir[4096];
    if (dbld_env_lxc_name(env, container, sizeof container)) return -1;
    if (dbld_env_lxc_config(s, env, config, sizeof config)) return -1;
    strcpy(configdir, config);
    *strrchr(configdir, '/') = 0;
    /* Prefer liblxc; fall back to lxc-start. */
    if (lxc_handle() && dlsym(lxc_handle(), "lxc_container_new")) {
        struct lxc_container *c = lxc_open(container, configdir);
        if (!c) return dbld_fail(s, "lxc_container_new failed for '%s'", container);
        int running = c->is_running ? c->is_running(c) : 0;
        int rc = 0;
        if (!running) {
            if (!c->start || !c->start(c, 0, NULL)) rc = dbld_fail(s, "liblxc failed to start container '%s'", container);
            else if (c->wait && !c->wait(c, "RUNNING", 10)) rc = dbld_fail(s, "container '%s' did not reach RUNNING", container);
        }
        if (c->want_close) c->want_close(c);
        if (!rc) dbld_env_notify(env);
        return rc;
    }
    if (!have_executable("lxc-start")) return dbld_fail(s, "neither liblxc nor lxc-start is available");
    char *argv[] = {"lxc-start", "-n", container, "-f", config, "-d", NULL};
    int rc = run_tool(s, argv);
    if (!rc) dbld_env_notify(env);
    return rc;
}

int dbld_env_stop(dbld_store *s, const char *env) {
    char backend[32];
    if (dbld_env_backend(s, env, backend, sizeof backend)) return -1;
    if (!strcmp(backend, "rootfs")) return dbld_fail(s, "environment '%s' uses the rootfs backend", env);
    if (!strcmp(backend, "qemu")) return dbld_fail(s, "qemu backend has no persistent guest to stop");
    char container[160], config[4096], configdir[4096];
    if (dbld_env_lxc_name(env, container, sizeof container)) return -1;
    if (dbld_env_lxc_config(s, env, config, sizeof config)) return -1;
    strcpy(configdir, config);
    *strrchr(configdir, '/') = 0;
    if (lxc_handle() && dlsym(lxc_handle(), "lxc_container_new")) {
        struct lxc_container *c = lxc_open(container, configdir);
        if (!c) return dbld_fail(s, "lxc_container_new failed for '%s'", container);
        int rc = 0;
        if (c->is_running && c->is_running(c) && (!c->stop || !c->stop(c))) rc = dbld_fail(s, "liblxc failed to stop container '%s'", container);
        if (c->want_close) c->want_close(c);
        if (!rc) dbld_env_notify(env);
        return rc;
    }
    if (!have_executable("lxc-stop")) return dbld_fail(s, "neither liblxc nor lxc-stop is available");
    char *argv[] = {"lxc-stop", "-n", container, NULL};
    int rc = run_tool(s, argv);
    if (!rc) dbld_env_notify(env);
    return rc;
}

/* ── backend-aware execution ─────────────────────────────────── */

static int exec_qemu(dbld_store *s, const char *env, const char *root, char *const argv[]) {
    const char *qemu = NULL;
    if (!access("/usr/bin/qemu-x86_64", X_OK)) qemu = "qemu-x86_64";
    else if (have_executable("qemu-x86_64")) qemu = "qemu-x86_64";
    else if (have_executable("qemu-aarch64")) qemu = "qemu-aarch64";
    else return dbld_fail(s, "qemu user-mode binary not found for environment '%s'", env);
    pid_t pid = fork();
    if (pid < 0) return dbld_fail(s, "fork qemu command failed");
    if (!pid) {
        char path[8192];
        const char *old = getenv("PATH");
        snprintf(path, sizeof path, "%s/bin:%s", root, old ? old : "/usr/bin:/bin");
        setenv("PATH", path, 1);
        setenv("DOMBUILD_ENV", env, 1);
        setenv("VENVFS_ROOT", root, 1);
        /* qemu-<arch> -L <root> <cmd> <args...>: guest root doubles as
         * the sysroot so absolute guest paths resolve inside the env. */
        size_t count = 0;
        while (argv[count]) ++count;
        char **args = malloc((count + 4) * sizeof *args);
        if (!args) _exit(127);
        args[0] = (char *)qemu;
        args[1] = "-L";
        args[2] = (char *)root;
        for (size_t i = 0; i <= count; ++i) args[3 + i] = argv[i];
        execvp(qemu, args);
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return dbld_fail(s, "wait qemu command failed");
    return WIFEXITED(status) && !WEXITSTATUS(status) ? 0
        : dbld_fail(s, "qemu environment command failed (%d)", WIFEXITED(status) ? WEXITSTATUS(status) : 128);
}

static int exec_lxc(dbld_store *s, const char *env, const char *root, char *const argv[]) {
    char container[160], config[4096], configdir[4096];
    if (dbld_env_lxc_name(env, container, sizeof container)) return -1;
    if (dbld_env_lxc_config(s, env, config, sizeof config)) return -1;
    strcpy(configdir, config);
    *strrchr(configdir, '/') = 0;
    int running = -1;
    if (lxc_handle()) running = lxc_running_api(container, configdir);
    if (running < 0) running = have_executable("lxc-info") ? lxc_is_running_cli(container) : 0;
    if (!running) return dbld_fail(s, "container '%s' is not running (use 'env start %s')", container, env);
    /* lxc-attach runs argv inside the container's namespaces. Propagate
     * the VenvFS environment explicitly; --clear-env is avoided so the
     * container's base PATH survives and ours is prepended. */
    size_t count = 0;
    while (argv[count]) ++count;
    char pathvar[8192];
    snprintf(pathvar, sizeof pathvar, "PATH=%s/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", root);
    char envvar[256], rootvar[8192];
    snprintf(envvar, sizeof envvar, "DOMBUILD_ENV=%s", env);
    snprintf(rootvar, sizeof rootvar, "VENVFS_ROOT=%s", root);
    char **args = malloc((count + 12) * sizeof *args);
    if (!args) return dbld_fail(s, "cannot allocate container command");
    size_t i = 0;
    args[i++] = "lxc-attach";
    args[i++] = "-n";
    args[i++] = container;
    args[i++] = "--";
    args[i++] = "env";
    args[i++] = pathvar;
    args[i++] = envvar;
    args[i++] = rootvar;
    for (size_t k = 0; k <= count; ++k) args[i++] = argv[k];
    int rc = run_tool(s, args);
    free(args);
    return rc;
}

/* Dispatched by dbld_env_exec: rootfs and stopped-container fallback use
 * the historical fork/exec; running LXC containers attach; qemu uses
 * user-mode emulation. Declared here so vshell.c stays small. */
int dbld_env_exec_backend(dbld_store *s, const char *env, const char *root, char *const argv[]) {
    char backend[32];
    if (dbld_env_backend(s, env, backend, sizeof backend)) return -1;
    if (!strcmp(backend, "qemu")) return exec_qemu(s, env, root, argv);
    if (!strcmp(backend, "lxc")) {
        char status[32];
        if (!dbld_env_status(s, env, status, sizeof status) && !strcmp(status, "running"))
            return exec_lxc(s, env, root, argv);
        if (!strcmp(status, "lxc-unavailable"))
            return dbld_fail(s, "environment '%s' requests the lxc backend but no LXC runtime was found", env);
        /* Stopped container: run against the rootfs directly. This keeps
         * install/test workflows usable without privileges. The fallback
         * is announced so isolation is never silently dropped. */
        fprintf(stderr, "DOMBuild: container '%s' is stopped; running against its rootfs without isolation\n", env);
    }
    return -2; /* caller falls back to plain fork/exec */
}
