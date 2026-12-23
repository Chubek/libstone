#include "dombuild/service_internal.h"
#include <archive.h>
#include <archive_entry.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

static int pack(dbld_store *s, struct archive *a, const char *path, const char *relative, const char *root, unsigned depth) {
    if (depth > 128) return dbld_fail(s, "package directory nesting or symlink cycle exceeds 128 levels");
    struct stat st;
    if (lstat(path, &st)) return dbld_fail(s, "cannot stat %s", path);
    char resolved[4096];
    if (S_ISLNK(st.st_mode)) {
        if (!realpath(path, resolved)) return dbld_fail(s, "broken package symlink: %s", path);
        size_t length = strlen(root);
        if (strncmp(resolved, root, length) || (resolved[length] && resolved[length] != '/'))
            return dbld_fail(s, "package symlink escapes source: %s", path);
        path = resolved;
        if (stat(path, &st)) return dbld_fail(s, "cannot stat package symlink target");
    }
    if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) return dbld_fail(s, "unsupported package entry: %s", path);
    if (*relative) {
        struct archive_entry *e = archive_entry_new();
        archive_entry_set_pathname(e, relative);
        archive_entry_set_filetype(e, S_ISDIR(st.st_mode) ? AE_IFDIR : AE_IFREG);
        archive_entry_set_perm(e, S_ISDIR(st.st_mode) || (st.st_mode & 0111) ? 0755 : 0644);
        archive_entry_set_size(e, S_ISREG(st.st_mode) ? st.st_size : 0);
        archive_entry_set_mtime(e, 0, 0);
        archive_entry_set_uid(e, 0); archive_entry_set_gid(e, 0);
        int rc = archive_write_header(a, e);
        archive_entry_free(e);
        if (rc != ARCHIVE_OK) return dbld_fail(s, "archive header: %s", archive_error_string(a));
        if (S_ISREG(st.st_mode)) {
            FILE *in = fopen(path, "rb");
            if (!in) return dbld_fail(s, "cannot read %s", path);
            char buf[65536]; size_t n; rc = 0;
            while ((n = fread(buf, 1, sizeof buf, in)))
                if (archive_write_data(a, buf, n) != (la_ssize_t)n) { rc = -1; break; }
            if (ferror(in)) rc = -1;
            fclose(in);
            return rc ? dbld_fail(s, "archive data failed: %s", path) : 0;
        }
    }
    struct dirent **entries;
    int count = scandir(path, &entries, NULL, alphasort);
    if (count < 0) return dbld_fail(s, "cannot enumerate %s", path);
    int rc = 0;
    for (int i = 0; i < count; ++i) {
        const char *name = entries[i]->d_name;
        if (!rc && strcmp(name, ".") && strcmp(name, "..") && strcmp(name, ".git")) {
            char child[4096], rel[4096];
            if (dbld_join(s, child, sizeof child, path, name)) rc = -1;
            else if (*relative) rc = dbld_join(s, rel, sizeof rel, relative, name);
            else snprintf(rel, sizeof rel, "%s", name);
            if (!rc) rc = pack(s, a, child, rel, root, depth + 1);
        }
        free(entries[i]);
    }
    free(entries); return rc;
}
int dbld_snapshot(dbld_store *s, const char *source, const char *destination) {
    struct stat st;
    if (!source || lstat(source, &st)) return dbld_fail(s, "source does not exist: %s", source ? source : "");
    /* Prevent archiving a store into itself in either direction. */
    char absolute[4096];
    if (!realpath(source, absolute)) return dbld_fail(s, "cannot resolve source");
    size_t len = strlen(absolute);
    if (S_ISDIR(st.st_mode) && !strncmp(s->root, absolute, len) && (s->root[len] == '/' || !s->root[len]))
        return dbld_fail(s, "package source contains the store");
    size_t rootlen = strlen(s->root);
    if (!strncmp(absolute, s->root, rootlen) && (absolute[rootlen] == '/' || !absolute[rootlen])) {
        /* Payloads staged under tmp/ and environment roots under envs/ live
         * inside the store by design (git checkouts, venvfs: snapshots).
         * Anything else (store root, blobs, catalogue) must not recurse. */
        char tmpdir[4096], envsdir[4096];
        size_t tmplen = 0, envslen = 0;
        if (!dbld_join(s, tmpdir, sizeof tmpdir, s->root, "tmp")) tmplen = strlen(tmpdir);
        if (!dbld_join(s, envsdir, sizeof envsdir, s->root, "envs")) envslen = strlen(envsdir);
        int staged = (tmplen && !strncmp(absolute, tmpdir, tmplen) && (absolute[tmplen] == '/' || !absolute[tmplen]));
        int envroot = (envslen && !strncmp(absolute, envsdir, envslen) && (absolute[envslen] == '/' || !absolute[envslen]));
        if (!staged && !envroot) return dbld_fail(s, "package source is inside the store");
    }
    struct archive *a = archive_write_new();
    archive_write_set_format_pax_restricted(a);
    archive_write_add_filter_gzip(a);
    archive_write_set_filter_option(a, "gzip", "timestamp", NULL);
    int rc = archive_write_open_filename(a, destination) == ARCHIVE_OK ? 0 : dbld_fail(s, "cannot create archive");
    const char *name = strrchr(absolute, '/'); name = name ? name + 1 : absolute;
    if (!rc) rc = pack(s, a, absolute, S_ISDIR(st.st_mode) ? "" : name, absolute, 0);
    if (archive_write_close(a) != ARCHIVE_OK && !rc) rc = dbld_fail(s, "archive close failed");
    archive_write_free(a); return rc;
}
static int safe_relative(const char *p) {
    if (!p || !*p || *p == '/' || strchr(p, '\\')) return 0;
    while (*p) {
        const char *end = strchr(p, '/'); size_t n = end ? (size_t)(end - p) : strlen(p);
        if (!n || (n == 2 && !strncmp(p, "..", 2))) return 0;
        p += n; if (*p) ++p;
    }
    return 1;
}
int dbld_extract(dbld_store *s, const char *payload, const char *destination) {
    struct archive *a = archive_read_new();
    archive_read_support_filter_all(a); archive_read_support_format_tar(a);
    int rc = archive_read_open_filename(a, payload, 65536) == ARCHIVE_OK ? 0 : dbld_fail(s, "cannot open package archive");
    if (!rc && dbld_mkdirs(destination)) rc = dbld_fail(s, "cannot create extraction root");
    struct archive_entry *e; int next = ARCHIVE_EOF;
    while (!rc && (next = archive_read_next_header(a, &e)) == ARCHIVE_OK) {
        const char *name = archive_entry_pathname(e);
        if (!safe_relative(name) || archive_entry_symlink(e) || archive_entry_hardlink(e)) {
            rc = dbld_fail(s, "invalid archive entry: %s", name ? name : ""); break;
        }
        char path[4096];
        if (dbld_join(s, path, sizeof path, destination, name)) { rc = -1; break; }
        if (archive_entry_filetype(e) == AE_IFDIR) {
            if (dbld_mkdirs(path)) rc = dbld_fail(s, "cannot create archive directory");
            continue;
        }
        if (archive_entry_filetype(e) != AE_IFREG) { rc = dbld_fail(s, "unsupported archive file type"); break; }
        char parent[4096]; strcpy(parent, path); *strrchr(parent, '/') = 0;
        if (dbld_mkdirs(parent)) { rc = dbld_fail(s, "cannot create archive parent"); break; }
        int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, archive_entry_perm(e) & 0755);
        if (fd < 0) { rc = dbld_fail(s, "cannot create archive file: %s", name); break; }
        char buf[65536]; la_ssize_t n;
        while ((n = archive_read_data(a, buf, sizeof buf)) > 0) {
            size_t pos = 0;
            while (pos < (size_t)n) {
                ssize_t written = write(fd, buf + pos, (size_t)n - pos);
                if (written < 0 && errno == EINTR) continue;
                if (written <= 0) { rc = dbld_fail(s, "archive write failed"); break; }
                pos += (size_t)written;
            }
            if (rc) break;
        }
        if (n < 0) rc = dbld_fail(s, "archive read failed");
        close(fd);
    }
    if (!rc && next != ARCHIVE_EOF) rc = dbld_fail(s, "malformed archive: %s", archive_error_string(a));
    archive_read_free(a); return rc;
}
