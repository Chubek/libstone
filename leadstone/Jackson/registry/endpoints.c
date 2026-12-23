#include "dombuild/service_internal.h"
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>

int dbld_registry_search(dbld_store *, const char *, char **);
int dbld_registry_digest(const char *);
static int send_all(int fd, const void *data, size_t size) {
    const char *p = data;
    while (size) {
        ssize_t n = send(fd, p, size, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        size -= (size_t)n; p += n;
    }
    return 0;
}
static int header(int fd, int status, const char *type, size_t size) {
    const char *reason = status == 200 ? "OK" : status == 404 ? "Not Found" : status == 405 ? "Method Not Allowed" : "Bad Request";
    char data[512];
    int n = snprintf(data, sizeof data, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", status, reason, type, size);
    return send_all(fd, data, (size_t)n);
}
int dbld_registry_send(int fd, int status, const char *type, const void *body, size_t size) {
    return header(fd, status, type, size) || send_all(fd, body, size) ? -1 : 0;
}
int dbld_registry_route(dbld_store *s, int fd, const char *target) {
    char *body = NULL; const char *type = "application/json"; int rc = 0;
    if (!strcmp(target, "/health")) return dbld_registry_send(fd, 200, type, "{\"status\":\"ok\"}\n", 16);
    if (!strcmp(target, "/")) { type = "text/html; charset=utf-8"; rc = dbld_registry_view(s, &body); }
    else if (!strcmp(target, "/v1/packages") || !strncmp(target, "/v1/packages?", 13)) rc = dbld_registry_search(s, target, &body);
    else if (!strncmp(target, "/v1/packages/", 13)) {
        char name[128], version[64]; const char *part = target + 13, *slash = strchr(part, '/');
        if (!slash || (size_t)(slash - part) >= sizeof name || strlen(slash + 1) >= sizeof version) rc = -1;
        else {
            memcpy(name, part, (size_t)(slash - part)); name[slash - part] = 0; strcpy(version, slash + 1);
            if (!dbld_valid_component(name) || !dbld_valid_component(version)) rc = -1;
            else { type = "text/plain"; rc = dbld_registry_manifest(s, name, version, &body); }
        }
    } else if (!strncmp(target, "/v1/blobs/", 10) && dbld_registry_digest(target + 10)) {
        char path[4096], relative[100]; snprintf(relative, sizeof relative, "blobs/%s", target + 10);
        if (dbld_join(s, path, sizeof path, s->root, relative)) rc = -1;
        else {
            int file = open(path, O_RDONLY | O_NOFOLLOW); struct stat st;
            if (file >= 0 && !fstat(file, &st) && S_ISREG(st.st_mode)) {
                rc = header(fd, 200, "application/gzip", (size_t)st.st_size);
                char data[65536]; ssize_t n;
                while (!rc && (n = read(file, data, sizeof data)) > 0) rc = send_all(fd, data, (size_t)n);
                close(file); return rc;
            }
            if (file >= 0) close(file);
            rc = -1;
        }
    } else rc = -1;
    if (rc || !body) { free(body); return dbld_registry_send(fd, 404, "text/plain", "not found\n", 10); }
    rc = dbld_registry_send(fd, 200, type, body, strlen(body)); free(body); return rc;
}
