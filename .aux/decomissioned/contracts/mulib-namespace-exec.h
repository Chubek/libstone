/**
 * @file mulib-namespace-exec.h
 * Linux native-program launcher. Define MULIB_IMPL_NAMESPACE_EXEC in one
 * translation unit with _GNU_SOURCE. Requires native LP64 x86-64 or
 * little-endian AArch64,
 * user/PID/mount/IPC/UTS namespaces, pidfds, close_range, the Linux mount API
 * (including mount_setattr), and seccomp. Restricted kernels fail closed.
 *
 * A fresh root exposes only the caller's explicit mounts, a fresh procfs,
 * private temporary storage, and the stdio selected by the caller. Mounts are
 * nonrecursive, nosuid, nodev (except explicitly supplied device nodes), and
 * read-only unless marked writable. Stdio accepts regular files, pipes,
 * character devices and, in shared network mode, sockets. The command starts
 * with no_new_privs and empty capability sets. A private PID 1 reaps children; when the command
 * exits, remaining namespace processes are terminated. This is not a resource
 * limiter or protection from kernel vulnerabilities, inherited environment,
 * deliberate stdio channels, or data/services explicitly exposed by mounts.
 * The isolated network mode uses a new, unconfigured network namespace and
 * prevents socket creation/contact. Filtered mode shares the host network
 * namespace but permits only IPv4/IPv6 socket creation; the caller must
 * install its traffic policy before release. Both modes allow only local
 * connection-oriented UNIX socketpairs and reject inherited socket stdio.
 * Unrestricted host networking is available explicitly.
 *
 * Use exclusively owned child handles. The host must not auto-reap or wait on
 * these children elsewhere. Host environment, cwd, and stdio must be stable
 * while the caller prepares and starts a launch. Do not fork another child
 * that retains this launch's private descriptors. No global handlers or
 * process settings are changed by the parent.
 */
#ifndef MULIB_NAMESPACE_EXEC_H
#define MULIB_NAMESPACE_EXEC_H

#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mulib_ns_exec_directory {
    const char *path; /* absolute, canonical target path; parents listed first */
    mode_t mode;
} mulib_ns_exec_directory_t;

typedef struct mulib_ns_exec_mount {
    int source_fd; /* distinct borrowed O_PATH descriptor above stdio */
    const char *source_path; /* absolute source path without symlinks */
    const char *target; /* absolute, canonical target path in new root */
    int writable;
    int device; /* only trusted character devices; parent directory must exist */
} mulib_ns_exec_mount_t;

enum mulib_ns_exec_network {
    MULIB_NS_EXEC_NET_NONE,
    MULIB_NS_EXEC_NET_HOST,
    MULIB_NS_EXEC_NET_FILTERED
};

typedef struct mulib_ns_exec_spec {
    const char *cwd;
    const char *const *executables; /* ordered execve candidates, NULL terminated */
    const char *const *argv; /* passed directly to execve, including argv[0] */
    const char *const *env;
    const mulib_ns_exec_directory_t *directories;
    size_t directory_count;
    const mulib_ns_exec_mount_t *mounts; /* parents before children */
    size_t mount_count;
    unsigned stdio_mask; /* inherit each selected fd 0..2; use /dev/null otherwise */
    enum mulib_ns_exec_network network;
} mulib_ns_exec_spec_t;

typedef struct mulib_ns_exec {
    pid_t pid;
    int pidfd;
    int control;
    int startup;
} mulib_ns_exec_t;

#define MULIB_NS_EXEC_INIT {0, -1, -1, -1}

enum mulib_ns_exec_stage {
    MULIB_NS_EXEC_GATE = 1, MULIB_NS_EXEC_ID_MAP, MULIB_NS_EXEC_ROOT,
    MULIB_NS_EXEC_MOUNT_SOURCE, MULIB_NS_EXEC_MOUNT_TARGET, MULIB_NS_EXEC_MOUNT_CLONE,
    MULIB_NS_EXEC_MOUNT_ATTR, MULIB_NS_EXEC_MOUNT_ATTACH,
    MULIB_NS_EXEC_PROC, MULIB_NS_EXEC_CWD,
    MULIB_NS_EXEC_FDS, MULIB_NS_EXEC_CREDS, MULIB_NS_EXEC_FORK,
    MULIB_NS_EXEC_FILTER, MULIB_NS_EXEC_SIGNALS, MULIB_NS_EXEC_PROGRAM
};

typedef struct mulib_ns_exec_error {
    int stage;
    int error;
    size_t mount_index;
} mulib_ns_exec_error_t;

/* Returns 0 or -1 with errno. Child waits for release; attach external
 * restrictions to pid before release so it and every descendant inherit them. */
int mulib_ns_exec_start(mulib_ns_exec_t *out, const mulib_ns_exec_spec_t *spec);
int mulib_ns_exec_release(mulib_ns_exec_t *child);
/* Call after startup fd becomes readable/hung up. Returns 0 on EOF, 1 for a
 * reported setup/exec error, -1 for a read error. Closes the startup fd. */
int mulib_ns_exec_startup(mulib_ns_exec_t *child, mulib_ns_exec_error_t *error);
/* Call when pidfd is readable. Returns waitpid-compatible command status.
 * Clears owned descriptors even on error. */
int mulib_ns_exec_wait(mulib_ns_exec_t *child, int *status);
/* Kill via pidfd and reap; accepts an empty handle. */
void mulib_ns_exec_cancel(mulib_ns_exec_t *child);

#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_NAMESPACE_EXEC) && !defined(MULIB_NAMESPACE_EXEC_IMPLEMENTED)
#define MULIB_NAMESPACE_EXEC_IMPLEMENTED

#include <errno.h>
#if defined(__linux__) && defined(__LP64__) && \
    (defined(__x86_64__) || (defined(__aarch64__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__))
#include <fcntl.h>
#include <limits.h>
#include <linux/audit.h>
#include <linux/capability.h>
#include <linux/filter.h>
#include <linux/mount.h>
#include <linux/openat2.h>
#include <linux/sched.h>
#include <linux/seccomp.h>
#include <linux/securebits.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static void mulib_ne_close_(int fd)
{
    if (fd >= 0)
        (void)close(fd);
}

static void mulib_ne_clear_(mulib_ns_exec_t *child)
{
    mulib_ne_close_(child->pidfd);
    mulib_ne_close_(child->control);
    mulib_ne_close_(child->startup);
    child->pid = 0;
    child->pidfd = child->control = child->startup = -1;
}

static int mulib_ne_pair_(int pair[2])
{
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) < 0)
        return -1;
    for (int i = 0; i < 2; ++i) {
        if (pair[i] >= 5)
            continue;
        int fd = fcntl(pair[i], F_DUPFD_CLOEXEC, 5);
        const int error = errno;
        close(pair[i]);
        pair[i] = fd;
        if (fd < 0) {
            close(pair[1 - i]);
            errno = error;
            return -1;
        }
    }
    return 0;
}

static ssize_t mulib_ne_send_(int fd, const void *value, size_t size)
{
    ssize_t n;
    do { n = send(fd, value, size, MSG_NOSIGNAL); } while (n < 0 && errno == EINTR);
    return n;
}

static ssize_t mulib_ne_recv_(int fd, void *value, size_t size, int flags)
{
    ssize_t n;
    do { n = recv(fd, value, size, flags); } while (n < 0 && errno == EINTR);
    return n;
}

static void mulib_ne_mount_fail_(int fd, int stage, size_t index)
{
    const mulib_ns_exec_error_t error = {stage, errno, index};
    (void)mulib_ne_send_(fd, &error, sizeof(error));
    _exit(125);
}

static void mulib_ne_fail_(int fd, int stage)
{
    mulib_ne_mount_fail_(fd, stage, (size_t)-1);
}

static int mulib_ne_map_(const char *path, const char *value, size_t size)
{
    const int fd = open(path, O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return -1;
    ssize_t written;
    do { written = write(fd, value, size); } while (written < 0 && errno == EINTR);
    const int error = written < 0 ? errno : EIO;
    close(fd);
    if (written == (ssize_t)size)
        return 0;
    errno = error;
    return -1;
}

static int mulib_ne_target_(int root, const char *path)
{
    struct open_how how;
    how.flags = O_PATH | O_CLOEXEC;
    how.mode = 0;
    how.resolve = RESOLVE_IN_ROOT | RESOLVE_NO_SYMLINKS;
    return (int)syscall(SYS_openat2, root, path, &how, sizeof(how));
}

static void mulib_ne_reopen_(const mulib_ns_exec_mount_t *item, size_t index, int report)
{
    /* open_tree rejects a source path on a mount owned by another namespace.
     * Reopen in this namespace and check against the parent's pinned inode
     * before replacing the inherited descriptor in our private fd table. */
    struct open_how how;
    how.flags = O_PATH | O_CLOEXEC | (item->device ? 0 : O_DIRECTORY);
    how.mode = 0;
    how.resolve = RESOLVE_NO_SYMLINKS;
    const int fd = (int)syscall(SYS_openat2, AT_FDCWD, item->source_path, &how, sizeof(how));
    struct stat expected, actual;
    if (fd < 0 || fstat(item->source_fd, &expected) < 0 || fstat(fd, &actual) < 0)
        mulib_ne_mount_fail_(report, MULIB_NS_EXEC_MOUNT_SOURCE, index);
    if (actual.st_dev != expected.st_dev || actual.st_ino != expected.st_ino) {
        errno = ESTALE;
        mulib_ne_mount_fail_(report, MULIB_NS_EXEC_MOUNT_SOURCE, index);
    }
    if (dup3(fd, item->source_fd, O_CLOEXEC) < 0)
        mulib_ne_mount_fail_(report, MULIB_NS_EXEC_MOUNT_SOURCE, index);
    close(fd);
}

static void mulib_ne_bind_(int root, const mulib_ns_exec_mount_t *item, size_t index, int report)
{
    const int target = mulib_ne_target_(root, item->target);
    if (target < 0)
        mulib_ne_mount_fail_(report, MULIB_NS_EXEC_MOUNT_TARGET, index);
    const int tree = (int)syscall(SYS_open_tree, item->source_fd, "",
                                  AT_EMPTY_PATH | OPEN_TREE_CLONE | OPEN_TREE_CLOEXEC);
    if (tree < 0)
        mulib_ne_mount_fail_(report, MULIB_NS_EXEC_MOUNT_CLONE, index);
    const struct mount_attr attr = {
        (unsigned long long)(MOUNT_ATTR_NOSUID | (item->device ? 0 : MOUNT_ATTR_NODEV)
                             | (item->writable ? 0 : MOUNT_ATTR_RDONLY)),
        0, 0, 0
    };
    if (syscall(SYS_mount_setattr, tree, "", AT_EMPTY_PATH, &attr, sizeof(attr)) < 0)
        mulib_ne_mount_fail_(report, MULIB_NS_EXEC_MOUNT_ATTR, index);
    if (syscall(SYS_move_mount, tree, "", target, "", MOVE_MOUNT_F_EMPTY_PATH |
                MOVE_MOUNT_T_EMPTY_PATH) < 0)
        mulib_ne_mount_fail_(report, MULIB_NS_EXEC_MOUNT_ATTACH, index);
    close(tree);
    close(target);
}

static void mulib_ne_root_(const mulib_ns_exec_spec_t *spec, int report)
{
    const mode_t old_umask = umask(0);
    for (size_t i = 0; i < spec->mount_count; ++i)
        mulib_ne_reopen_(&spec->mounts[i], i, report);
    /* Sources in this mount namespace are pinned, even beneath host /tmp. */
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) < 0 ||
        mount("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV, "mode=0755") < 0 ||
        chdir("/tmp") < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_ROOT);
    const int root = open(".", O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (root < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_ROOT);
    for (size_t i = 0; i < spec->directory_count; ++i) {
        const mulib_ns_exec_directory_t *dir = &spec->directories[i];
        if (mkdirat(root, dir->path + 1, dir->mode) < 0)
            mulib_ne_fail_(report, MULIB_NS_EXEC_ROOT);
    }
    for (size_t i = 0; i < spec->mount_count; ++i) {
        const mulib_ns_exec_mount_t *item = &spec->mounts[i];
        if (!item->device)
            continue;
        const int fd = openat(root, item->target + 1, O_WRONLY | O_CREAT | O_EXCL |
                              O_NOFOLLOW | O_CLOEXEC, 0600);
        if (fd < 0)
            mulib_ne_fail_(report, MULIB_NS_EXEC_ROOT);
        close(fd);
    }
    for (size_t i = 0; i < spec->mount_count; ++i)
        mulib_ne_bind_(root, &spec->mounts[i], i, report);
    if (mount("proc", "proc", "proc", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC,
              NULL) < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_PROC);
    if (symlink("/proc/self/fd", "dev/fd") < 0 ||
        symlink("/proc/self/fd/0", "dev/stdin") < 0 ||
        symlink("/proc/self/fd/1", "dev/stdout") < 0 ||
        symlink("/proc/self/fd/2", "dev/stderr") < 0 ||
        syscall(SYS_pivot_root, ".", ".") < 0 ||
        umount2(".", MNT_DETACH) < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_ROOT);
    close(root);
    umask(old_umask);
    if (chdir(spec->cwd) < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_CWD);
}

static int mulib_ne_credentials_(void)
{
    for (int capability = 0;; ++capability) {
        if (prctl(PR_CAPBSET_READ, capability, 0L, 0L, 0L) < 0) {
            if (errno != EINVAL || capability <= CAP_SETPCAP)
                return -1;
            break;
        }
        if (prctl(PR_CAPBSET_DROP, capability, 0L, 0L, 0L) < 0)
            return -1;
    }
    struct __user_cap_header_struct header = {_LINUX_CAPABILITY_VERSION_3, 0};
    struct __user_cap_data_struct caps[2] = {{0, 0, 0}, {0, 0, 0}};
    if (prctl(PR_SET_SECUREBITS, (long)(SECBIT_NOROOT | SECBIT_NOROOT_LOCKED),
              0L, 0L, 0L) < 0 ||
        prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL, 0L, 0L, 0L) < 0 ||
        syscall(SYS_capset, &header, caps) < 0 ||
        prctl(PR_SET_DUMPABLE, 0L, 0L, 0L, 0L) < 0 ||
        prctl(PR_SET_NO_NEW_PRIVS, 1L, 0L, 0L, 0L) < 0)
        return -1;
    return 0;
}

#if defined(__x86_64__)
#define MULIB_NE_AUDIT_ARCH AUDIT_ARCH_X86_64
#else
#define MULIB_NE_AUDIT_ARCH AUDIT_ARCH_AARCH64
#endif
#define MULIB_NE_LOAD_NR BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr))
#define MULIB_NE_LOAD_ARG(n) BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[n]))
#define MULIB_NE_RET(code) BPF_STMT(BPF_RET | BPF_K, (code))
#define MULIB_NE_DENY(number, error) \
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (number), 0, 1), \
    MULIB_NE_RET(SECCOMP_RET_ERRNO | (error))
#define MULIB_NE_CLONE_FLAGS (CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWNET | \
                              CLONE_NEWIPC | CLONE_NEWUTS | CLONE_NEWCGROUP | CLONE_NEWTIME)

static int mulib_ne_filter_(enum mulib_ns_exec_network network)
{
    const int isolated = network == MULIB_NS_EXEC_NET_NONE;
    const int filtered = network == MULIB_NS_EXEC_NET_FILTERED;
    const int restricted = network != MULIB_NS_EXEC_NET_HOST;
    /* Both supported architectures use clone flags as the first argument.
     * Little-endian native ABIs only; prohibit compat and x32 syscall tables. */
    struct sock_filter rules[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, MULIB_NE_AUDIT_ARCH, 1, 0),
        MULIB_NE_RET(SECCOMP_RET_KILL_PROCESS),
        MULIB_NE_LOAD_NR,
#if defined(__x86_64__)
        BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1),
        MULIB_NE_RET(SECCOMP_RET_KILL_PROCESS),
#endif
        MULIB_NE_DENY(SYS_unshare, EPERM),
        MULIB_NE_DENY(SYS_setns, EPERM),
        /* libc falls back to clone for ordinary forks and threads. */
        MULIB_NE_DENY(SYS_clone3, ENOSYS),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_clone, 0, 3),
        MULIB_NE_LOAD_ARG(0),
        BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, MULIB_NE_CLONE_FLAGS, 0, 1),
        MULIB_NE_RET(SECCOMP_RET_ERRNO | EPERM),
        MULIB_NE_LOAD_NR,
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_ioctl, 0, 5),
        MULIB_NE_LOAD_ARG(1),
        MULIB_NE_DENY(TIOCSTI, EPERM),
        MULIB_NE_DENY(TIOCLINUX, EPERM),
        MULIB_NE_LOAD_NR,
        MULIB_NE_DENY(isolated ? SYS_socket : UINT32_MAX, EAFNOSUPPORT),
        MULIB_NE_DENY(isolated ? SYS_connect : UINT32_MAX, EAFNOSUPPORT),
        MULIB_NE_DENY(SYS_io_uring_setup, ENOSYS),
        MULIB_NE_DENY(SYS_io_uring_enter, ENOSYS),
        MULIB_NE_DENY(SYS_io_uring_register, ENOSYS),
        /* A filtered launch can create only sockets covered by the IP policy. */
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, filtered ? SYS_socket : UINT32_MAX, 0, 4),
        MULIB_NE_LOAD_ARG(0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET, 2, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET6, 1, 0),
        MULIB_NE_RET(SECCOMP_RET_ERRNO | EAFNOSUPPORT),
        MULIB_NE_LOAD_NR,
        /* Keep local IPC without permitting datagrams to external UNIX peers. */
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, restricted ? SYS_socketpair : UINT32_MAX, 0, 8),
        MULIB_NE_LOAD_ARG(0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_UNIX, 1, 0),
        MULIB_NE_RET(SECCOMP_RET_ERRNO | EAFNOSUPPORT),
        MULIB_NE_LOAD_ARG(1),
        BPF_STMT(BPF_ALU | BPF_AND | BPF_K, ~(unsigned)(SOCK_CLOEXEC | SOCK_NONBLOCK)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SOCK_STREAM, 2, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SOCK_SEQPACKET, 1, 0),
        MULIB_NE_RET(SECCOMP_RET_ERRNO | EAFNOSUPPORT),
        MULIB_NE_RET(SECCOMP_RET_ALLOW)
    };
    struct sock_fprog program = {(unsigned short)(sizeof(rules) / sizeof(rules[0])), rules};
    return (int)syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &program);
}

#undef MULIB_NE_AUDIT_ARCH
#undef MULIB_NE_LOAD_NR
#undef MULIB_NE_LOAD_ARG
#undef MULIB_NE_RET
#undef MULIB_NE_DENY
#undef MULIB_NE_CLONE_FLAGS

static void mulib_ne_program_(const mulib_ns_exec_spec_t *spec, const sigset_t *mask)
{
    const int report = 4;
    close(3);
    if (mulib_ne_filter_(spec->network) < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_FILTER);
    struct sigaction action;
    action.sa_handler = SIG_DFL;
    action.sa_flags = 0;
    sigemptyset(&action.sa_mask);
    for (int sig = 1; sig < NSIG; ++sig) {
        if (sig == SIGKILL || sig == SIGSTOP)
            continue;
        struct sigaction old;
        if (sigaction(sig, NULL, &old) < 0) {
            if (errno != EINVAL) /* libc reserves internal signals */
                mulib_ne_fail_(report, MULIB_NS_EXEC_SIGNALS);
        } else if (old.sa_handler != SIG_IGN && sigaction(sig, &action, NULL) < 0) {
            mulib_ne_fail_(report, MULIB_NS_EXEC_SIGNALS);
        }
    }
    if (sigprocmask(SIG_SETMASK, mask, NULL) < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_SIGNALS);
    int denied = 0;
    for (const char *const *path = spec->executables; *path; ++path) {
        syscall(SYS_execve, *path, spec->argv, spec->env);
        if (errno == EACCES)
            denied = 1;
        else if (errno != ENOENT && errno != ENOTDIR)
            mulib_ne_fail_(report, MULIB_NS_EXEC_PROGRAM);
    }
    errno = denied ? EACCES : ENOENT;
    mulib_ne_fail_(report, MULIB_NS_EXEC_PROGRAM);
}

static void mulib_ne_child_(const mulib_ns_exec_spec_t *spec, const sigset_t *mask,
                            int control, int report, const char *uid, size_t uid_len,
                            const char *gid, size_t gid_len)
{
    unsigned char go;
    if (prctl(PR_SET_PDEATHSIG, SIGKILL, 0L, 0L, 0L) < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_GATE);
    if (mulib_ne_recv_(control, &go, sizeof(go), 0) != sizeof(go) || go != 'G')
        _exit(125);
    if (mulib_ne_map_("/proc/self/uid_map", uid, uid_len) < 0 ||
        mulib_ne_map_("/proc/self/setgroups", "deny\n", 5) < 0 ||
        mulib_ne_map_("/proc/self/gid_map", gid, gid_len) < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_ID_MAP);
    for (int fd = 0; fd < 3; ++fd) {
        if (!(spec->stdio_mask & (1u << fd))) {
            const int null_fd = open("/dev/null", O_RDWR | O_NOFOLLOW);
            if (null_fd < 0)
                mulib_ne_fail_(report, MULIB_NS_EXEC_FDS);
            if (null_fd != fd) {
                if (dup3(null_fd, fd, 0) < 0)
                    mulib_ne_fail_(report, MULIB_NS_EXEC_FDS);
                close(null_fd);
            }
            continue;
        }
        struct stat st;
        const int flags = fcntl(fd, F_GETFL);
        if (flags < 0 || fstat(fd, &st) < 0)
            mulib_ne_fail_(report, MULIB_NS_EXEC_FDS);
        if ((flags & O_PATH) ||
            !(S_ISREG(st.st_mode) || S_ISFIFO(st.st_mode) || S_ISCHR(st.st_mode) ||
              (spec->network == MULIB_NS_EXEC_NET_HOST && S_ISSOCK(st.st_mode)))) {
            errno = EINVAL;
            mulib_ne_fail_(report, MULIB_NS_EXEC_FDS);
        }
    }
    mulib_ne_root_(spec, report);
    if (dup3(control, 3, O_CLOEXEC) < 0 || dup3(report, 4, O_CLOEXEC) < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_FDS);
    report = 4;
    if (syscall(SYS_close_range, 5u, UINT_MAX, 0u) < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_FDS);
    if (mulib_ne_credentials_() < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_CREDS);
    struct sigaction action;
    action.sa_handler = SIG_DFL;
    action.sa_flags = 0;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGCHLD, &action, NULL) < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_SIGNALS);
    const long program = syscall(SYS_clone, (unsigned long)SIGCHLD, 0L, 0L, 0L, 0L);
    if (program < 0)
        mulib_ne_fail_(report, MULIB_NS_EXEC_FORK);
    if (program == 0)
        mulib_ne_program_(spec, mask);
    close(report);
    for (int fd = 0; fd < 3; ++fd)
        close(fd);
    int status;
    for (;;) {
        const pid_t done = waitpid(-1, &status, 0);
        if (done == program)
            break;
        if (done < 0 && errno != EINTR)
            _exit(125);
    }
    if (mulib_ne_send_(3, &status, sizeof(status)) != sizeof(status))
        _exit(125);
    _exit(0);
}

int mulib_ns_exec_start(mulib_ns_exec_t *out, const mulib_ns_exec_spec_t *spec)
{
    if (!out || out->pid || !spec || !spec->cwd || !spec->argv || !spec->argv[0] ||
        !spec->env || !spec->executables || !spec->executables[0] ||
        (spec->directory_count && !spec->directories) || (spec->mount_count && !spec->mounts) ||
        spec->network < MULIB_NS_EXEC_NET_NONE || spec->network > MULIB_NS_EXEC_NET_FILTERED ||
        (spec->stdio_mask & ~7u)) {
        errno = EINVAL;
        return -1;
    }
    struct sigaction child_action;
    if (sigaction(SIGCHLD, NULL, &child_action) < 0)
        return -1;
    if (child_action.sa_handler == SIG_IGN || (child_action.sa_flags & SA_NOCLDWAIT) ||
        getuid() != geteuid() || getgid() != getegid()) {
        errno = EINVAL;
        return -1;
    }
    char uid[64], gid[64];
    const int uid_len = snprintf(uid, sizeof(uid), "%lu %lu 1\n",
                                 (unsigned long)getuid(), (unsigned long)getuid());
    const int gid_len = snprintf(gid, sizeof(gid), "%lu %lu 1\n",
                                 (unsigned long)getgid(), (unsigned long)getgid());
    if (uid_len <= 0 || uid_len >= (int)sizeof(uid) || gid_len <= 0 || gid_len >= (int)sizeof(gid)) {
        errno = EINVAL;
        return -1;
    }
    int control[2], report[2];
    if (mulib_ne_pair_(control) < 0)
        return -1;
    if (mulib_ne_pair_(report) < 0) {
        const int error = errno;
        close(control[0]);
        close(control[1]);
        errno = error;
        return -1;
    }
    sigset_t blocked, previous;
    sigfillset(&blocked);
    long pid = -1;
    int pidfd = -1;
    if (sigprocmask(SIG_SETMASK, &blocked, &previous) == 0) {
        const unsigned long flags = SIGCHLD | CLONE_PIDFD | CLONE_NEWUSER | CLONE_NEWNS |
                                    CLONE_NEWPID | CLONE_NEWIPC | CLONE_NEWUTS |
                                    (spec->network == MULIB_NS_EXEC_NET_NONE ? CLONE_NEWNET : 0);
        pid = syscall(SYS_clone, flags, 0L, &pidfd, 0L, 0L);
        if (pid == 0) {
            close(control[0]);
            close(report[0]);
            mulib_ne_child_(spec, &previous, control[1], report[1], uid, (size_t)uid_len,
                             gid, (size_t)gid_len);
        }
        const int error = errno;
        (void)sigprocmask(SIG_SETMASK, &previous, NULL);
        errno = error;
    }
    const int error = errno;
    close(control[1]);
    close(report[1]);
    if (pid < 0) {
        close(control[0]);
        close(report[0]);
        errno = error;
        return -1;
    }
    out->pid = (pid_t)pid;
    out->pidfd = pidfd;
    out->control = control[0];
    out->startup = report[0];
    return 0;
}

int mulib_ns_exec_release(mulib_ns_exec_t *child)
{
    if (!child || child->pid <= 0 || child->control < 0) {
        errno = EINVAL;
        return -1;
    }
    const unsigned char go = 'G';
    return mulib_ne_send_(child->control, &go, sizeof(go)) == sizeof(go) ? 0 : -1;
}

int mulib_ns_exec_startup(mulib_ns_exec_t *child, mulib_ns_exec_error_t *error)
{
    if (!child || child->startup < 0 || !error) {
        errno = EINVAL;
        return -1;
    }
    const ssize_t size = mulib_ne_recv_(child->startup, error, sizeof(*error), MSG_TRUNC);
    const int saved = errno;
    close(child->startup);
    child->startup = -1;
    if (size == 0 || size == sizeof(*error))
        return size != 0;
    errno = size < 0 ? saved : EPROTO;
    return -1;
}

int mulib_ns_exec_wait(mulib_ns_exec_t *child, int *status)
{
    if (!child || child->pid <= 0 || !status) {
        errno = EINVAL;
        return -1;
    }
    int init_status, result = -1;
    pid_t pid;
    do { pid = waitpid(child->pid, &init_status, 0); } while (pid < 0 && errno == EINTR);
    if (pid > 0) {
        if (WIFSIGNALED(init_status)) {
            *status = init_status;
            result = 0;
        } else if (mulib_ne_recv_(child->control, status, sizeof(*status),
                                  MSG_DONTWAIT | MSG_TRUNC) == sizeof(*status)) {
            result = 0;
        } else {
            errno = EPROTO;
        }
    }
    const int error = errno;
    mulib_ne_clear_(child);
    errno = error;
    return result;
}

void mulib_ns_exec_cancel(mulib_ns_exec_t *child)
{
    if (!child || child->pid <= 0)
        return;
    mulib_ne_close_(child->control);
    child->control = -1;
    /* If the host syscall policy blocks pidfd_send_signal, the exclusively
     * owned unreaped child still pins the numeric PID. */
    if (syscall(SYS_pidfd_send_signal, child->pidfd, SIGKILL, NULL, 0u) < 0 && errno != ESRCH)
        (void)kill(child->pid, SIGKILL);
    int status;
    (void)mulib_ns_exec_wait(child, &status);
}
#else
int mulib_ns_exec_start(mulib_ns_exec_t *out, const mulib_ns_exec_spec_t *spec)
{ (void)out; (void)spec; errno = ENOSYS; return -1; }
int mulib_ns_exec_release(mulib_ns_exec_t *child)
{ (void)child; errno = ENOSYS; return -1; }
int mulib_ns_exec_startup(mulib_ns_exec_t *child, mulib_ns_exec_error_t *error)
{ (void)child; (void)error; errno = ENOSYS; return -1; }
int mulib_ns_exec_wait(mulib_ns_exec_t *child, int *status)
{ (void)child; (void)status; errno = ENOSYS; return -1; }
void mulib_ns_exec_cancel(mulib_ns_exec_t *child) { (void)child; }
#endif
#endif
