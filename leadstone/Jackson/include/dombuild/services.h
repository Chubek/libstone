#ifndef DOMBUILD_SERVICES_H
#define DOMBUILD_SERVICES_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* All functions return 0 on success, -1 on failure. Rows are caller-owned.
 * Contexts own a SQLite connection; use a separate context per thread.
 * name/version pairs are immutable; digests identify gzip-tar payloads. */
typedef struct dbld_store dbld_store;
typedef struct dbld_package {
    char name[128];
    char version[64];
    char source[4096];
    char sha256[65];
    char path[4096];
    int64_t size;
} dbld_package;
typedef int (*dbld_row_fn)(const dbld_package *, void *);

int dbld_open(const char *root, dbld_store **out);
void dbld_close(dbld_store *store);
const char *dbld_error(const dbld_store *store);
const char *dbld_store_root(const dbld_store *store);
int dbld_fail(dbld_store *store, const char *format, ...);
int dbld_valid_component(const char *value);
int dbld_sha256(const char *path, char digest[65]);
int dbld_mkdirs(const char *path);
int dbld_copy(const char *source, const char *destination);

int dbld_pool_add(dbld_store *, const char *name, const char *version,
                  const char *source, dbld_package *out);
int dbld_pool_get(dbld_store *, const char *name, const char *version, dbld_package *out);
int dbld_pool_search(dbld_store *, const char *query, dbld_row_fn, void *);
int dbld_pool_verify(dbld_store *, const dbld_package *);
int dbld_pool_prune(dbld_store *, int *removed);
int dbld_pool_backup(dbld_store *, const char *destination);
int dbld_pool_watch(dbld_store *, unsigned interval, unsigned iterations);
void dbld_log(FILE *, const char *event, const char *detail);

int dbld_manifest_read(dbld_store *, const char *path, dbld_package *out);
int dbld_manifest_write(dbld_store *, const dbld_package *, const char *path);
int dbld_version_compare(const char *a, const char *b);
int dbld_fetch(dbld_store *, const char *manifest, int offline, dbld_package *out);
int dbld_download(dbld_store *, const char *url, const char *destination);
int dbld_git_checkout(dbld_store *, const char *url, const char *revision, const char *destination);
int dbld_snapshot(dbld_store *, const char *source, const char *destination);
int dbld_extract(dbld_store *, const char *archive, const char *destination);
int dbld_registry_serve(dbld_store *, const char *host, unsigned port);

int dbld_env_create(dbld_store *, const char *name);
int dbld_env_create_ex(dbld_store *, const char *name, const char *backend);
int dbld_env_backend(dbld_store *, const char *env, char *out, size_t capacity);
int dbld_env_set_backend(dbld_store *, const char *env, const char *backend);
int dbld_env_start(dbld_store *, const char *env);
int dbld_env_stop(dbld_store *, const char *env);
int dbld_env_status(dbld_store *, const char *env, char *out, size_t capacity);
int dbld_lxc_available(void);
int dbld_qemu_available(void);
int dbld_env_install(dbld_store *, const char *env, const char *package, const char *version);
int dbld_env_remove(dbld_store *, const char *env);
int dbld_env_search(dbld_store *, const char *env, dbld_row_fn, void *);
int dbld_env_root(dbld_store *, const char *env, char *out, size_t capacity);
int dbld_env_exec(dbld_store *, const char *env, char *const argv[]);
int dbld_env_mount(dbld_store *, const char *env, const char *mountpoint);
/* Invoke termboxctl from PATH. NULL backend selects vm, NULL directory
 * selects /var/termbox. Names are immutable. Arguments are borrowed. */
int dbld_env_compile_termbox(dbld_store *, const char *env, const char *name,
                           const char *backend, const char *directory);
int dbld_env_notify(const char *env);
/* Foreground, environment-scoped Unix IPC service. SIGINT/SIGTERM stop it.
 * Client operations: root, status, backend, list, exec COMMAND [ARGS...].
 * Standard descriptors are passed to the server; no shell parsing occurs. */
int dbld_env_serve(dbld_store *, const char *env, const char *socket_path);
int dbld_env_connect(dbld_store *, const char *socket_path, char *const argv[]);
/* AES-256-GCM sealed files: key is exactly 64 hexadecimal digits. */
int dbld_seal(dbld_store *, const char *input, const char *output, const char *key, int decrypt);

/* Shared CLI dispatcher: handled=0 means this is a build-engine command. */
int dbld_services_cli(int argc, char **argv, int *handled);

#ifdef __cplusplus
}
#endif
#endif
