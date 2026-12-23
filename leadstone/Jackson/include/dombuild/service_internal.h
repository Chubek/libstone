#ifndef DOMBUILD_SERVICE_INTERNAL_H
#define DOMBUILD_SERVICE_INTERNAL_H
#include "dombuild/services.h"
#include <sqlite3.h>
#include <limits.h>

struct dbld_store {
    sqlite3 *db;
    char root[PATH_MAX];
    char error[1024];
    int lock_fd;
};
int dbld_sql(dbld_store *, const char *sql);
int dbld_lock(dbld_store *);
void dbld_unlock(dbld_store *);
int dbld_join(dbld_store *, char *out, size_t capacity, const char *a, const char *b);
int dbld_temp(dbld_store *, char out[4096]);
int dbld_remove_tree(const char *path);
void dbld_read_row(sqlite3_stmt *, dbld_package *);
int dbld_publish(dbld_store *, const dbld_package *, const char *payload, dbld_package *out);
int dbld_http(dbld_store *, const char *url, const char *destination, const char *protocols);
int dbld_ftp(dbld_store *, const char *, const char *);
int dbld_fetch_registry(dbld_store *, const char *, const char *);
int dbld_fetch_monorepo(dbld_store *, const char *, const char *);
int dbld_fetch_env(dbld_store *, const char *, const char *);
int dbld_fetch_pool(dbld_store *, const char *, const char *);
int dbld_registry_route(dbld_store *, int fd, const char *target);
int dbld_registry_catalogue(dbld_store *, const char *query, char **out);
int dbld_registry_manifest(dbld_store *, const char *, const char *, char **out);
int dbld_registry_view(dbld_store *, char **out);
int dbld_registry_send(int fd, int status, const char *type, const void *body, size_t size);
int dbld_env_index(dbld_store *, const char *, const dbld_package *);
int dbld_env_exists(dbld_store *, const char *);
int dbld_env_check_path(dbld_store *, const char *);
int dbld_env_cached(dbld_store *, const dbld_package *, const char *);
int dbld_fuse_mount(dbld_store *, const char *, const char *);
int dbld_env_valid_backend(const char *);
int dbld_env_backend_path(dbld_store *, const char *, char *, size_t);
int dbld_env_lxc_name(const char *, char *, size_t);
int dbld_env_lxc_config(dbld_store *, const char *, char *, size_t);
#endif
