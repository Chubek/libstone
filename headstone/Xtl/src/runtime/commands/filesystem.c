#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#define _XOPEN_SOURCE 700
#include "../internal.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* Native Unix filesystem commands.  Tcl 9 does not implicitly expand ~. */
static int result_string(Xtl_Interp *ip, const char *s, int n)
{
    Xtl_Obj *o = Xtl_NewStringObj(s, n);
    if (!o) return Xtl_SetError(ip, "out of memory");
    Xtl_SetObjResult(ip, o);
    Xtl_DecrRefCount(o);
    return XTL_OK;
}

static int result_int(Xtl_Interp *ip, long n)
{
    Xtl_Obj *o = Xtl_NewIntObj(n);
    if (!o) return Xtl_SetError(ip, "out of memory");
    Xtl_SetObjResult(ip, o);
    Xtl_DecrRefCount(o);
    return XTL_OK;
}

static const char *path_arg(Xtl_Interp *ip, Xtl_Obj *o)
{
    int n;
    const char *s = Xtl_GetStringFromObj(o, &n);
    if (memchr(s, 0, (size_t)n)) {
        Xtl_SetError(ip, "file name contains a null character");
        return NULL;
    }
    return s;
}

static int os_error(Xtl_Interp *ip, const char *verb, const char *path)
{
    return Xtl_SetError(ip, "couldn't %s \"%s\": %s", verb, path, strerror(errno));
}

/* Remove duplicate and trailing separators without resolving . or ... */
static char *clean_path(const char *s)
{
    size_t n = strlen(s), j = 0;
    char *r = dt_malloc(n + 1);
    if (!r) return NULL;
    for (size_t i = 0; i < n; i++)
        if (s[i] != '/' || j == 0 || r[j-1] != '/') r[j++] = s[i];
    if (j > 1 && r[j-1] == '/') j--;
    r[j] = 0;
    return r;
}

static char *join_piece(const char *base, const char *part)
{
    size_t n = strlen(base);
    int sep = n && base[n - 1] != '/';
    size_t size = n + sep + strlen(part) + 1;
    char *path = dt_malloc(size);
    if (path) snprintf(path, size, "%s%s%s", base, sep ? "/" : "", part);
    return path;
}

static void pop_piece(char *path)
{
    char *slash = strrchr(path, '/');
    slash[slash == path ? 1 : 0] = 0;
}

static char *link_target(const char *path);

/* Find the longest existing prefix, leaving the final path component alone. */
static char *normalize_parents(const char *path)
{
    char *prefix = dt_strdup(path);
    if (!prefix) return NULL;
    while (strcmp(prefix, "/")) {
        pop_piece(prefix);
        char *real = realpath(prefix, NULL);
        if (real) {
            const char *suffix = path + strlen(prefix);
            if (*suffix == '/') suffix++;
            char *out = join_piece(real, suffix);
            free(real);
            dt_free(prefix);
            return out;
        }
    }
    return prefix; /* path is "/" */
}

static char *normalize_path_depth(const char *path, unsigned depth)
{
    if (depth > 40) { errno = ELOOP; return NULL; }
    char *out;
    if (*path == '/') out = dt_strdup("/");
    else {
        char *cwd = getcwd(NULL, 0);
        if (!cwd) return NULL;
        out = dt_strdup(cwd);
        free(cwd);
    }
    if (!out) return NULL;
    char *parts = dt_strdup(path);
    if (!parts) { dt_free(out); return NULL; }
    char *save;
    for (char *p = strtok_r(parts, "/", &save); p; p = strtok_r(NULL, "/", &save)) {
        if (!strcmp(p, ".")) continue;
        if (!strcmp(p, "..")) {
            char *real = realpath(out, NULL);
            if (real) {
                char *next = dt_strdup(real);
                free(real);
                if (!next) { dt_free(out); dt_free(parts); return NULL; }
                dt_free(out);
                out = next;
            } else {
                /* realpath cannot resolve a dangling link, but Tcl still
                 * follows its target when the next component is "..". */
                struct stat st;
                if (lstat(out, &st) == 0 && S_ISLNK(st.st_mode)) {
                    char *target = link_target(out);
                    if (!target) { dt_free(out); dt_free(parts); return NULL; }
                    char *base = dt_strdup(out);
                    if (!base) { dt_free(target); dt_free(out); dt_free(parts); return NULL; }
                    pop_piece(base);
                    char *combined = *target == '/' ? dt_strdup(target) : join_piece(base, target);
                    dt_free(base);
                    dt_free(target);
                    if (!combined) { dt_free(out); dt_free(parts); return NULL; }
                    char *next = normalize_path_depth(combined, depth + 1);
                    dt_free(combined);
                    if (!next) { dt_free(out); dt_free(parts); return NULL; }
                    dt_free(out);
                    out = next;
                }
            }
            pop_piece(out);
        } else {
            char *next = join_piece(out, p);
            dt_free(out);
            out = next;
            if (!out) { dt_free(parts); return NULL; }
        }
    }
    char *normal = normalize_parents(out);
    dt_free(out);
    dt_free(parts);
    return normal;
}

static char *normalize_path(const char *path)
{
    return normalize_path_depth(path, 0);
}

static int list_piece(Xtl_Obj *list, const char *s, int n)
{
    Xtl_Obj *item = Xtl_NewStringObj(s, n);
    if (!item) return XTL_ERROR;
    int rc = Xtl_ListAppendObj(list, item);
    Xtl_DecrRefCount(item);
    return rc;
}

static const char *home_dir(Xtl_Interp *ip, const char *user)
{
    if (!user || !*user) {
        const char *home = getenv("HOME");
        if (!home) Xtl_SetError(ip, "HOME environment variable not set");
        return home;
    }
    struct passwd *pw = getpwnam(user);
    if (!pw) {
        Xtl_SetError(ip, "user \"%s\" doesn't exist", user);
        return NULL;
    }
    return pw->pw_dir;
}

static int cmd_pwd(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)data; (void)objv;
    if (objc != 1) return Xtl_WrongArgs(ip, "pwd");
    char *cwd = getcwd(NULL, 0);
    if (!cwd) return os_error(ip, "get working directory", ".");
    int rc = result_string(ip, cwd, -1);
    free(cwd);
    return rc;
}

static int cmd_cd(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)data;
    if (objc > 2) return Xtl_WrongArgs(ip, "cd ?dirName?");
    const char *path = objc == 2 ? path_arg(ip, objv[1]) : home_dir(ip, NULL);
    if (!path) return XTL_ERROR;
    if (chdir(path) != 0) return os_error(ip, "change working directory to", path);
    return result_string(ip, "", 0);
}

static const char *file_type(mode_t m)
{
    if (S_ISREG(m)) return "file";
    if (S_ISDIR(m)) return "directory";
    if (S_ISLNK(m)) return "link";
    if (S_ISCHR(m)) return "characterSpecial";
    if (S_ISBLK(m)) return "blockSpecial";
    if (S_ISFIFO(m)) return "fifo";
    if (S_ISSOCK(m)) return "socket";
    return "unknown";
}

static char *link_target(const char *path)
{
    size_t cap = 256;
    for (;;) {
        char *buf = dt_malloc(cap + 1);
        if (!buf) { errno = ENOMEM; return NULL; }
        ssize_t n = readlink(path, buf, cap);
        if (n < 0) {
            int saved = errno;
            dt_free(buf);
            errno = saved;
            return NULL;
        }
        if ((size_t)n < cap) {
            buf[n] = 0;
            return buf;
        }
        dt_free(buf);
        if (cap > 1024 * 1024) { errno = ENAMETOOLONG; return NULL; }
        cap *= 2;
    }
}

static int read_link(Xtl_Interp *ip, const char *path)
{
    char *target = link_target(path);
    if (!target) return os_error(ip, "read link", path);
    int rc = result_string(ip, target, -1);
    dt_free(target);
    return rc;
}

static int is_dot_dir(const char *name)
{
    return !strcmp(name, ".") || !strcmp(name, "..");
}

/* Recurse using directory descriptors so a link replacing a directory cannot
 * redirect traversal to its target. */
static int delete_entry(int parent, const char *name, int force)
{
    struct stat st;
    if (fstatat(parent, name, &st, AT_SYMLINK_NOFOLLOW) < 0)
        return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return unlinkat(parent, name, 0);
    if (unlinkat(parent, name, AT_REMOVEDIR) == 0) return 0;
    if (!force || (errno != ENOTEMPTY && errno != EEXIST)) return -1;
    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    DIR *dir = fdopendir(fd);
    if (!dir) {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }
    int saved = 0;
    mode_t restore = 0;
    int changed_mode = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) { saved = errno; break; }
        if (is_dot_dir(entry->d_name)) continue;
        if (delete_entry(fd, entry->d_name, 1) == 0) continue;
        saved = errno;
        if (!changed_mode && (saved == EACCES || saved == EPERM) && fstat(fd, &st) == 0) {
            restore = st.st_mode & 07777;
            if ((restore & S_IRWXU) != S_IRWXU && fchmod(fd, restore | S_IRWXU) == 0) {
                changed_mode = 1;
                if (delete_entry(fd, entry->d_name, 1) == 0) continue;
                saved = errno;
            }
        }
        break;
    }
    if (!saved && unlinkat(parent, name, AT_REMOVEDIR) < 0) saved = errno;
    if (saved && changed_mode) (void)fchmod(fd, restore);
    closedir(dir);
    if (saved) { errno = saved; return -1; }
    return 0;
}

static int delete_path(const char *path, int force)
{
    const char *tail = strrchr(path, '/');
    tail = tail ? tail + 1 : path;
    if (!*path) return 0;
    if (!*tail || is_dot_dir(tail)) { errno = EINVAL; return -1; }
    return delete_entry(AT_FDCWD, path, force);
}

static int copy_data(int in, int out)
{
    char buf[16384];
    for (;;) {
        ssize_t n = read(in, buf, sizeof(buf));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return n < 0 ? -1 : 0;
        for (ssize_t pos = 0; pos < n;) {
            ssize_t written = write(out, buf + pos, (size_t)(n - pos));
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) { if (!written) errno = EIO; return -1; }
            pos += written;
        }
    }
}

static int copy_times(int fd, const struct stat *st)
{
#ifdef __APPLE__
    const struct timespec times[] = {st->st_atimespec, st->st_mtimespec};
#else
    const struct timespec times[] = {st->st_atim, st->st_mtim};
#endif
    return futimens(fd, times);
}

static int copy_regular(const char *src, const char *dst, int force)
{
    /* Publish a complete copy; a failed write leaves the old target intact. */
    const char *slash = strrchr(dst, '/');
    char *parent = slash ? dt_strndup(dst, (size_t)(slash - dst) + 1) : dt_strdup(".");
    if (!parent) { errno = ENOMEM; return -1; }
    char *temp = join_piece(parent, ".xtl-copy.XXXXXX");
    dt_free(parent);
    if (!temp) { errno = ENOMEM; return -1; }
    int in = open(src, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    int out = -1, rc = -1, created = 0;
    if (in >= 0) {
        struct stat st;
        if (fstat(in, &st) == 0) {
            if (!S_ISREG(st.st_mode)) errno = EINVAL;
            else if ((out = mkstemp(temp)) >= 0) {
                created = 1;
                rc = copy_data(in, out);
                if (rc == 0) rc = fchmod(out, st.st_mode & 07777);
                if (rc == 0) rc = copy_times(out, &st);
                int saved = errno;
                if (close(out) < 0 && rc == 0) rc = -1;
                else errno = saved;
                if (rc == 0) {
                    rc = force ? rename(temp, dst) : link(temp, dst);
                    if (force && rc == 0) created = 0;
                }
            }
        }
    }
    int saved = errno;
    if (created) unlink(temp);
    if (in >= 0) close(in);
    dt_free(temp);
    errno = saved;
    return rc;
}

static int copy_entry(const char *src, const char *dst, int force);

static int copy_directory(const char *src, const char *dst, const struct stat *st, int replace)
{
    char *real_src = realpath(src, NULL);
    char *normal_dst = normalize_path(dst);
    int saved = errno;
    if (!real_src || !normal_dst) {
        free(real_src); dt_free(normal_dst); errno = saved; return -1;
    }
    size_t n = strlen(real_src);
    int inside = !strncmp(real_src, normal_dst, n) &&
                 (n == 1 || normal_dst[n] == '/' || normal_dst[n] == '\0');
    free(real_src);
    dt_free(normal_dst);
    if (inside) { errno = EINVAL; return -1; }
    int fd = open(src, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    DIR *dir = fd >= 0 ? fdopendir(fd) : NULL;
    if (!dir) {
        saved = errno;
        if (fd >= 0) close(fd);
    } else if ((replace && rmdir(dst) < 0) || mkdir(dst, 0700) < 0) {
        saved = errno;
        closedir(dir);
    } else {
        for (;;) {
            errno = 0;
            struct dirent *entry = readdir(dir);
            if (!entry) { saved = errno; break; }
            if (is_dot_dir(entry->d_name)) continue;
            char *from = join_piece(src, entry->d_name);
            char *to = join_piece(dst, entry->d_name);
            saved = !from || !to ? ENOMEM : copy_entry(from, to, 0) < 0 ? errno : 0;
            dt_free(from);
            dt_free(to);
            if (saved) break;
        }
        closedir(dir);
    }
    if (!saved) {
        int out = open(dst, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (out < 0) saved = errno;
        else {
            if (copy_times(out, st) < 0 || fchmod(out, st->st_mode & 07777) < 0) saved = errno;
            close(out);
        }
    }
    if (saved) { errno = saved; return -1; }
    return 0;
}

static int copy_entry(const char *src, const char *dst, int force)
{
    struct stat from, to;
    if (lstat(src, &from) < 0) return -1;
    int replace = lstat(dst, &to) == 0;
    if (replace) {
        if (!force) { errno = EEXIST; return -1; }
        if (from.st_dev == to.st_dev && from.st_ino == to.st_ino) return 0;
        if (S_ISDIR(from.st_mode) != S_ISDIR(to.st_mode)) { errno = EISDIR; return -1; }
    } else if (errno != ENOENT) return -1;
    if (S_ISDIR(from.st_mode)) return copy_directory(src, dst, &from, replace);
    if (S_ISREG(from.st_mode)) return copy_regular(src, dst, force);
    if (S_ISLNK(from.st_mode) || S_ISFIFO(from.st_mode)) {
        char *target = S_ISLNK(from.st_mode) ? link_target(src) : NULL;
        if (S_ISLNK(from.st_mode) && !target) return -1;
        int rc = 0;
        if (force && unlink(dst) < 0 && errno != ENOENT) rc = -1;
        if (rc == 0) rc = target ? symlink(target, dst) : mkfifo(dst, from.st_mode & 07777);
        int saved = errno;
        dt_free(target);
        errno = saved;
        return rc;
    }
    errno = ENOTSUP;
    return -1;
}

static int move_entry(const char *src, const char *dst, int force)
{
    int rc;
#ifdef RENAME_NOREPLACE
    rc = force ? rename(src, dst) : renameat2(AT_FDCWD, src, AT_FDCWD, dst, RENAME_NOREPLACE);
    if (!force && rc < 0 && (errno == ENOSYS || errno == EINVAL))
#endif
    {
        struct stat st;
        if (!force && lstat(dst, &st) == 0) { errno = EEXIST; return -1; }
        rc = rename(src, dst);
    }
    if (rc < 0 && errno == EXDEV && copy_entry(src, dst, force) == 0)
        return delete_path(src, 1);
    return rc;
}

enum { FILE_COPY, FILE_DELETE, FILE_RENAME };

static int file_operation(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv, int operation)
{
    static const char *const verbs[] = {"copy", "delete", "rename"};
    const char *verb = verbs[operation];
    int arg = 2, force = 0;
    for (; arg < objc; arg++) {
        const char *opt = path_arg(ip, objv[arg]);
        if (!opt) return XTL_ERROR;
        if (*opt != '-') break;
        if (!strcmp(opt, "--")) { arg++; break; }
        if (strcmp(opt, "-force"))
            return Xtl_SetError(ip, "bad option \"%s\": must be -force or --", opt);
        force = 1;
    }
    if (operation == FILE_DELETE) {
        for (; arg < objc; arg++) {
            const char *path = path_arg(ip, objv[arg]);
            if (!path) return XTL_ERROR;
            char *clean = clean_path(path);
            if (!clean) return Xtl_SetError(ip, "out of memory");
            int rc = delete_path(clean, force);
            int saved = errno;
            dt_free(clean);
            if (rc < 0) { errno = saved; return os_error(ip, verb, path); }
        }
        return result_string(ip, "", 0);
    }
    if (objc - arg < 2)
        return Xtl_SetError(ip, "wrong # args: should be \"file %s ?-force? ?--? source ?source ...? target\"", verb);
    const char *target = path_arg(ip, objv[objc - 1]);
    if (!target) return XTL_ERROR;
    char *dst = clean_path(target);
    if (!dst) return Xtl_SetError(ip, "out of memory");
    struct stat st;
    int to_dir = stat(dst, &st) == 0 && S_ISDIR(st.st_mode);
    int rc = XTL_OK;
    if (!to_dir && objc - arg > 2)
        rc = Xtl_SetError(ip, "target \"%s\" is not a directory", target);
    for (; arg < objc - 1 && rc == XTL_OK; arg++) {
        const char *source = path_arg(ip, objv[arg]);
        if (!source) { rc = XTL_ERROR; break; }
        char *src = clean_path(source);
        if (!src) { rc = Xtl_SetError(ip, "out of memory"); break; }
        const char *base = strrchr(src, '/');
        char *to = to_dir ? join_piece(dst, base ? base + 1 : src) : dst;
        if (!to) rc = Xtl_SetError(ip, "out of memory");
        else if ((operation == FILE_COPY ? copy_entry(src, to, force) :
                                          move_entry(src, to, force)) < 0)
            rc = Xtl_SetError(ip, "couldn't %s \"%s\" to \"%s\": %s", verb, source, to, strerror(errno));
        if (to_dir) dt_free(to);
        dt_free(src);
    }
    dt_free(dst);
    return rc == XTL_OK ? result_string(ip, "", 0) : rc;
}

static int parse_permissions(Xtl_Interp *ip, Xtl_Obj *obj, mode_t old, mode_t *mode)
{
    long number;
    if (Xtl_GetIntFromObj(NULL, obj, &number) == XTL_OK) {
        *mode = (mode_t)number & 07777;
        return XTL_OK;
    }
    const char *value = path_arg(ip, obj);
    if (!value) return XTL_ERROR;
    if (strlen(value) == 9) {
        mode_t bits = 0;
        int i;
        for (i = 0; i < 9; i++) {
            char c = value[i];
            mode_t bit = (mode_t)0400 >> i;
            if (c == "rwx"[i % 3]) bits |= bit;
            else if (c == '-') continue;
            else if (i == 8 && (c == 't' || c == 'T')) {
                bits |= S_ISVTX;
                if (c == 't') bits |= bit;
            } else if ((i == 2 || i == 5) && (c == 's' || c == 'S')) {
                bits |= i == 2 ? S_ISUID : S_ISGID;
                if (c == 's') bits |= bit;
            } else break;
        }
        if (i == 9) { *mode = bits; return XTL_OK; }
    }
    old &= 07777;
    for (const char *p = value; *p;) {
        mode_t mask = 0, bits = 0;
        for (; *p; p++) {
            if (*p == 'u') mask |= 04700;
            else if (*p == 'g') mask |= 02070;
            else if (*p == 'o') mask |= 01007;
            else if (*p == 'a') mask |= 07777;
            else break;
        }
        if (!mask) mask = 07777;
        char op = *p++;
        if (op != '+' && op != '-' && op != '=') goto invalid;
        for (; *p && *p != ','; p++) {
            if (*p == 'r') bits |= 0444;
            else if (*p == 'w') bits |= 0222;
            else if (*p == 'x') bits |= 0111;
            else if (*p == 's') bits |= S_ISUID | S_ISGID;
            else if (*p == 't') bits |= S_ISVTX;
            else goto invalid;
        }
        if (op == '=') old &= ~mask;
        if (op == '-') old &= ~(bits & mask);
        else old |= bits & mask;
        if (*p == ',') p++;
    }
    if (*value) { *mode = old; return XTL_OK; }
invalid:
    return Xtl_SetError(ip, "unknown permission string format \"%s\"", value);
}

static int file_attributes(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    static const char *const options[] = {"-group", "-owner", "-permissions"};
    enum { GROUP, OWNER, PERMISSIONS };
    if (objc < 3 || (objc > 4 && !(objc % 2)))
        return Xtl_WrongArgs(ip, "file attributes name ?option? ?value option value ...?");
    const char *path = path_arg(ip, objv[2]);
    if (!path) return XTL_ERROR;
    struct stat st;
    if (stat(path, &st) < 0) return os_error(ip, "read attributes of", path);
    if (objc <= 4) {
        const char *opt = objc == 4 ? path_arg(ip, objv[3]) : NULL;
        if (objc == 4 && !opt) return XTL_ERROR;
        Xtl_Obj *list = opt ? NULL : Xtl_NewListObj();
        if (!opt && !list) return Xtl_SetError(ip, "out of memory");
        int rc = XTL_OK;
        for (int i = GROUP; i <= PERMISSIONS; i++) {
            if (opt && (!*opt || strncmp(options[i], opt, strlen(opt)))) continue;
            const char *text;
            char buf[64];
            if (i == GROUP) {
                struct group *gr = getgrgid(st.st_gid);
                snprintf(buf, sizeof(buf), "%lu", (unsigned long)st.st_gid);
                text = gr ? gr->gr_name : buf;
            } else if (i == OWNER) {
                struct passwd *pw = getpwuid(st.st_uid);
                snprintf(buf, sizeof(buf), "%lu", (unsigned long)st.st_uid);
                text = pw ? pw->pw_name : buf;
            } else {
                if (st.st_mode & 07777) snprintf(buf, sizeof(buf), "0o%03o", (unsigned)(st.st_mode & 07777));
                else strcpy(buf, "00000");
                text = buf;
            }
            if (opt) return result_string(ip, text, -1);
            if (list_piece(list, options[i], -1) != XTL_OK || list_piece(list, text, -1) != XTL_OK) {
                rc = Xtl_SetError(ip, "out of memory");
                break;
            }
        }
        if (opt) return Xtl_SetError(ip, "unknown file attribute \"%s\"", opt);
        if (rc == XTL_OK) Xtl_SetObjResult(ip, list);
        Xtl_DecrRefCount(list);
        return rc;
    }
    for (int arg = 3; arg < objc; arg += 2) {
        const char *opt = path_arg(ip, objv[arg]);
        const char *value = path_arg(ip, objv[arg + 1]);
        if (!opt || !value) return XTL_ERROR;
        if (!*opt) return Xtl_SetError(ip, "unknown file attribute \"%s\"", opt);
        int rc;
        if (!strncmp(options[PERMISSIONS], opt, strlen(opt))) {
            mode_t mode;
            if (stat(path, &st) < 0) return os_error(ip, "read permissions of", path);
            if (parse_permissions(ip, objv[arg + 1], st.st_mode, &mode) != XTL_OK) return XTL_ERROR;
            rc = chmod(path, mode);
        } else if (!strncmp(options[OWNER], opt, strlen(opt))) {
            struct passwd *pw = getpwnam(value);
            long number;
            if (!pw && Xtl_GetIntFromObj(NULL, objv[arg + 1], &number) != XTL_OK)
                return Xtl_SetError(ip, "user \"%s\" does not exist", value);
            if (!pw && (number < -1 || (number >= 0 && (unsigned long)(uid_t)number != (unsigned long)number)))
                return Xtl_SetError(ip, "user ID out of range");
            rc = chown(path, pw ? pw->pw_uid : (uid_t)number, (gid_t)-1);
        } else if (!strncmp(options[GROUP], opt, strlen(opt))) {
            struct group *gr = getgrnam(value);
            long number;
            if (!gr && Xtl_GetIntFromObj(NULL, objv[arg + 1], &number) != XTL_OK)
                return Xtl_SetError(ip, "group \"%s\" does not exist", value);
            if (!gr && (number < -1 || (number >= 0 && (unsigned long)(gid_t)number != (unsigned long)number)))
                return Xtl_SetError(ip, "group ID out of range");
            rc = chown(path, (uid_t)-1, gr ? gr->gr_gid : (gid_t)number);
        } else return Xtl_SetError(ip, "unknown file attribute \"%s\"", opt);
        if (rc < 0) return os_error(ip, "set attributes of", path);
    }
    return result_string(ip, "", 0);
}

static int temp_directory(Xtl_Interp *ip, const char *template)
{
    const char *slash = strrchr(template, '/');
    const char *base = slash ? slash + 1 : template;
    const char *system_dir = getenv("TMPDIR");
    if (!system_dir || !*system_dir) system_dir = "/tmp";
    char *dir = slash ? dt_strndup(template, (size_t)(slash - template) + 1) :
                       dt_strdup(system_dir);
    if (!dir) return Xtl_SetError(ip, "out of memory");
    char *prefix = join_piece(dir, *base ? base : "tcl");
    dt_free(dir);
    if (!prefix) return Xtl_SetError(ip, "out of memory");
    size_t n = strlen(prefix);
    char *path = dt_realloc(prefix, n + sizeof("_XXXXXX"));
    if (!path) { dt_free(prefix); return Xtl_SetError(ip, "out of memory"); }
    memcpy(path + n, "_XXXXXX", sizeof("_XXXXXX"));
    int rc;
    if (!mkdtemp(path)) rc = os_error(ip, "create temporary directory", path);
    else {
        rc = result_string(ip, path, -1);
        if (rc != XTL_OK) rmdir(path);
    }
    dt_free(path);
    return rc;
}

static int make_dir(Xtl_Interp *ip, const char *path)
{
    char *p = dt_strdup(path);
    if (!p) return Xtl_SetError(ip, "out of memory");
    if (!*p) { dt_free(p); errno = ENOENT; return os_error(ip, "create directory", path); }
    for (char *q = p + (p[0] == '/'); ; q++) {
        if (*q != '/' && *q != '\0') continue;
        char save = *q;
        *q = 0;
        if (*p && mkdir(p, 0777) != 0) {
            struct stat st;
            if (errno != EEXIST || stat(p, &st) != 0 || !S_ISDIR(st.st_mode)) {
                if (errno == EEXIST) errno = ENOTDIR;
                dt_free(p);
                return os_error(ip, "create directory", path);
            }
        }
        *q = save;
        if (!save) break;
    }
    dt_free(p);
    return XTL_OK;
}

static int stat_result(Xtl_Interp *ip, const struct stat *st, const char *var)
{
    const char *keys[] = {"atime", "ctime", "dev", "gid", "ino", "mode",
                          "mtime", "nlink", "size", "type", "uid"};
    long values[] = {(long)st->st_atime, (long)st->st_ctime, (long)st->st_dev,
                     (long)st->st_gid, (long)st->st_ino, (long)st->st_mode,
                     (long)st->st_mtime, (long)st->st_nlink, (long)st->st_size,
                     0, (long)st->st_uid};
    Xtl_Obj *list = var ? NULL : Xtl_NewListObj();
    if (!var && !list) return Xtl_SetError(ip, "out of memory");
    int rc = XTL_OK;
    for (int i = 0; i < 11 && rc == XTL_OK; i++) {
        Xtl_Obj *value = i == 9 ? Xtl_NewStringObj(file_type(st->st_mode), -1)
                                : Xtl_NewIntObj(values[i]);
        if (!value) { rc = Xtl_SetError(ip, "out of memory"); break; }
        if (var) rc = Xtl_SetVar2Ex(ip, var, keys[i], value, XTL_LEAVE_ERR_MSG);
        else {
            rc = list_piece(list, keys[i], -1);
            if (rc == XTL_OK) rc = Xtl_ListAppendObj(list, value);
        }
        Xtl_DecrRefCount(value);
    }
    if (rc == XTL_OK) {
        if (list) Xtl_SetObjResult(ip, list);
        else rc = result_string(ip, "", 0);
    }
    if (list) Xtl_DecrRefCount(list);
    return rc;
}

static int cmd_file(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)data;
    static const char *const names[] = {
        "atime", "attributes", "channels", "copy", "delete", "dirname",
        "executable", "exists", "extension", "home", "isdirectory", "isfile",
        "join", "link", "lstat", "mkdir", "mtime", "nativename", "normalize",
        "owned", "pathtype", "readable", "readlink", "rename", "rootname",
        "separator", "size", "split", "stat", "system", "tail", "tempdir",
        "tempfile", "tildeexpand", "type", "volumes", "writable"
    };
    if (objc < 2) return Xtl_WrongArgs(ip, "file option ?arg ...?");
    const char *opt = path_arg(ip, objv[1]);
    if (!opt) return XTL_ERROR;
    int op = -1, matches = 0;
    size_t len = strlen(opt);
    for (int i = 0; i < (int)(sizeof(names)/sizeof(*names)); i++) {
        if (!strcmp(opt, names[i])) { op = i; matches = 1; break; }
        if (len && !strncmp(opt, names[i], len)) { op = i; matches++; }
    }
    if (matches != 1) return Xtl_SetError(ip, "bad or ambiguous file option \"%s\"", opt);
    if (op == 1) return file_attributes(ip, objc, objv);
    if (op == 3) return file_operation(ip, objc, objv, FILE_COPY);
    if (op == 4) return file_operation(ip, objc, objv, FILE_DELETE);
    if (op == 23) return file_operation(ip, objc, objv, FILE_RENAME);
    if (op == 31) {
        if (objc > 3) return Xtl_WrongArgs(ip, "file tempdir ?template?");
        const char *template = objc == 3 ? path_arg(ip, objv[2]) : "";
        return template ? temp_directory(ip, template) : XTL_ERROR;
    }
    if (op == 35) {
        if (objc != 2) return Xtl_WrongArgs(ip, "file volumes");
        return result_string(ip, "/", 1);
    }
    if (op == 25) {
        if (objc > 3) return Xtl_WrongArgs(ip, "file separator ?name?");
        if (objc == 3 && !path_arg(ip, objv[2])) return XTL_ERROR;
        return result_string(ip, "/", 1);
    }
    if (op == 9) {
        if (objc > 3) return Xtl_WrongArgs(ip, "file home ?username?");
        const char *user = objc == 3 ? path_arg(ip, objv[2]) : NULL;
        if (objc == 3 && !user) return XTL_ERROR;
        const char *home = home_dir(ip, user);
        return home ? result_string(ip, home, -1) : XTL_ERROR;
    }
    if (op == 15) {
        for (int i = 2; i < objc; i++) {
            const char *p = path_arg(ip, objv[i]);
            if (!p || make_dir(ip, p) != XTL_OK) return XTL_ERROR;
        }
        return result_string(ip, "", 0);
    }
    if (op == 12) {
        if (objc < 3) return Xtl_WrongArgs(ip, "file join name ?name ...?");
        size_t size = 1;
        for (int i = 2; i < objc; i++) {
            const char *p = path_arg(ip, objv[i]);
            if (!p) return XTL_ERROR;
            size += strlen(p) + 1;
        }
        char *buf = dt_malloc(size);
        if (!buf) return Xtl_SetError(ip, "out of memory");
        buf[0] = 0;
        for (int i = 2; i < objc; i++) {
            const char *p = path_arg(ip, objv[i]);
            if (*p == '/') buf[0] = 0;
            if (*p && *buf && buf[strlen(buf)-1] != '/') strcat(buf, "/");
            strcat(buf, p);
        }
        char *clean = clean_path(buf);
        dt_free(buf);
        if (!clean) return Xtl_SetError(ip, "out of memory");
        int rc = result_string(ip, clean, -1);
        dt_free(clean);
        return rc;
    }
    if (op == 13) {
        int i = 2, hard = 0;
        if (objc > 2) {
            const char *arg = path_arg(ip, objv[2]);
            if (!arg) return XTL_ERROR;
            if (!strcmp(arg, "-hard") || !strcmp(arg, "-symbolic")) { hard = !strcmp(arg, "-hard"); i++; }
        }
        if (objc - i < 1 || objc - i > 2) return Xtl_WrongArgs(ip, "file link ?-linktype? linkName ?target?");
        const char *p = path_arg(ip, objv[i]);
        if (!p) return XTL_ERROR;
        if (objc - i == 1) return read_link(ip, p);
        const char *target = path_arg(ip, objv[i+1]);
        if (!target) return XTL_ERROR;
        if (!hard) {
            struct stat st;
            char *dir = dt_strdup(p);
            if (!dir) return Xtl_SetError(ip, "out of memory");
            char *slash = strrchr(dir, '/');
            if (!slash) { dt_free(dir); dir = dt_strdup("."); }
            else if (slash == dir) slash[1] = 0;
            else *slash = 0;
            if (!dir) return Xtl_SetError(ip, "out of memory");
            int fd = open(dir, O_RDONLY | O_DIRECTORY);
            dt_free(dir);
            if (fd < 0) return os_error(ip, "create link", p);
            int exists = fstatat(fd, target, &st, 0);
            int saved = errno;
            close(fd);
            if (exists != 0) {
                errno = saved;
                return Xtl_SetError(ip, "could not create new link \"%s\": target \"%s\" doesn't exist", p, target);
            }
        }
        if ((hard ? link(target, p) : symlink(target, p)) != 0) return os_error(ip, "create link", p);
        return result_string(ip, target, -1);
    }
    if (op == 14 || op == 28) {
        if (objc != 3 && objc != 4) return Xtl_WrongArgs(ip, "file stat name ?varName?");
        const char *p = path_arg(ip, objv[2]);
        if (!p) return XTL_ERROR;
        const char *var = objc == 4 ? path_arg(ip, objv[3]) : NULL;
        if (objc == 4 && !var) return XTL_ERROR;
        struct stat st;
        if ((op == 14 ? lstat(p, &st) : stat(p, &st)) != 0) return os_error(ip, "stat", p);
        return stat_result(ip, &st, var);
    }
    if ((op == 0 || op == 16) && objc == 4) {
        const char *p = path_arg(ip, objv[2]);
        if (!p) return XTL_ERROR;
        long value;
        if (Xtl_GetIntFromObj(ip, objv[3], &value) != XTL_OK) return XTL_ERROR;
        struct timespec times[2] = {{0, UTIME_OMIT}, {0, UTIME_OMIT}};
        int index = op == 0 ? 0 : 1;
        times[index].tv_sec = (time_t)value;
        times[index].tv_nsec = 0;
        if (utimensat(AT_FDCWD, p, times, 0) != 0) return os_error(ip, "set time on", p);
        return result_int(ip, value);
    }
    if (objc != 3) return Xtl_WrongArgs(ip, "file option name");
    const char *p = path_arg(ip, objv[2]);
    if (!p) return XTL_ERROR;
    if (op == 18) {
        if (!*p) return result_string(ip, "", 0);
        char *normal = normalize_path(p);
        if (!normal) return os_error(ip, "normalize", p);
        int rc = result_string(ip, normal, -1);
        dt_free(normal);
        return rc;
    }
    if (op == 33) {
        if (*p != '~') return result_string(ip, p, -1);
        const char *end = strchr(p, '/');
        size_t n = end ? (size_t)(end - p - 1) : strlen(p + 1);
        char *user = dt_strndup(p + 1, n);
        if (!user) return Xtl_SetError(ip, "out of memory");
        const char *home = home_dir(ip, user);
        dt_free(user);
        if (!home) return XTL_ERROR;
        size_t size = strlen(home) + (end ? strlen(end) : 0) + 1;
        char *out = dt_malloc(size);
        if (!out) return Xtl_SetError(ip, "out of memory");
        snprintf(out, size, "%s%s", home, end ? end : "");
        char *clean = clean_path(out);
        dt_free(out);
        if (!clean) return Xtl_SetError(ip, "out of memory");
        int rc = result_string(ip, clean, -1);
        dt_free(clean);
        return rc;
    }
    if (op == 20) return result_string(ip, *p == '/' ? "absolute" : "relative", -1);
    if (op == 29) return result_string(ip, "native", -1);
    if (op == 8 || op == 24) {
        const char *base = strrchr(p, '/');
        base = base ? base + 1 : p;
        const char *dot = strrchr(base, '.');
        return op == 8 ? result_string(ip, dot ? dot : "", -1)
                       : result_string(ip, p, dot ? (int)(dot-p) : -1);
    }
    if (op == 5 || op == 17 || op == 27 || op == 30) {
        char *clean = clean_path(p);
        if (!clean) return Xtl_SetError(ip, "out of memory");
        int rc;
        if (op == 17) rc = result_string(ip, clean, -1);
        else if (op == 27) {
            Xtl_Obj *list = Xtl_NewListObj();
            if (!list) { dt_free(clean); return Xtl_SetError(ip, "out of memory"); }
            char *q = clean;
            rc = XTL_OK;
            if (*q == '/') { rc = list_piece(list, "/", 1); q++; }
            while (*q && rc == XTL_OK) {
                char *end = strchr(q, '/');
                rc = list_piece(list, q, end ? (int)(end-q) : -1);
                if (!end) break;
                q = end + 1;
            }
            if (rc == XTL_OK) Xtl_SetObjResult(ip, list);
            Xtl_DecrRefCount(list);
            if (rc != XTL_OK) rc = Xtl_SetError(ip, "out of memory");
        } else {
            char *slash = strrchr(clean, '/');
            if (op == 30) rc = result_string(ip, slash ? slash + 1 : clean, -1);
            else if (!slash) rc = result_string(ip, ".", 1);
            else if (slash == clean) rc = result_string(ip, "/", 1);
            else rc = result_string(ip, clean, (int)(slash-clean));
        }
        dt_free(clean);
        return rc;
    }
    if (op == 22) return read_link(ip, p);
    if (op == 6 || op == 7 || op == 21 || op == 36)
        return result_int(ip, access(p, op == 6 ? X_OK : op == 7 ? F_OK : op == 21 ? R_OK : W_OK) == 0);
    if (op == 0 || op == 10 || op == 11 || op == 16 || op == 19 || op == 26 || op == 34) {
        struct stat st;
        int status = op == 34 ? lstat(p, &st) : stat(p, &st);
        if (op == 10 || op == 11 || op == 19)
            return result_int(ip, status == 0 && (op == 10 ? S_ISDIR(st.st_mode) : op == 11 ? S_ISREG(st.st_mode) : st.st_uid == geteuid()));
        if (status != 0) return os_error(ip, "stat", p);
        if (op == 34) return result_string(ip, file_type(st.st_mode), -1);
        return result_int(ip, (long)(op == 0 ? st.st_atime : op == 16 ? st.st_mtime : st.st_size));
    }
    return Xtl_SetError(ip, "file %s is not implemented", names[op]);
}

int Xtl_FilesystemCmdInit(Xtl_Interp *ip)
{
    if (Xtl_CreateObjCommand(ip, "file", cmd_file, NULL, NULL) != XTL_OK) return XTL_ERROR;
    if (Xtl_CreateObjCommand(ip, "cd", cmd_cd, NULL, NULL) != XTL_OK) return XTL_ERROR;
    return Xtl_CreateObjCommand(ip, "pwd", cmd_pwd, NULL, NULL);
}
