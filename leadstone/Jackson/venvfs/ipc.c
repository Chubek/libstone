#include "dombuild/service_internal.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <poll.h>

/* VFS1: magic, payload size, argc (network-order uint32), followed by
 * NUL-terminated arguments. The header carries exactly three SCM_RIGHTS
 * descriptors (stdin/out/err). Reply: network-order uint32, 0 or 1.
 * One request per connection; limits are part of protocol version 1. */
#define IPC_MAGIC 0x56465331u
#define IPC_LIMIT 65536u
#define IPC_ARGS 256u
static volatile sig_atomic_t stopping;
static void stop_server(int sig) { (void)sig; stopping = 1; }

/* Keep transport/received descriptors away from dup2's standard-I/O targets,
 * including when the embedding application has closed standard descriptors. */
static int above_stdio(int fd) {
    if (fd < 0 || fd > STDERR_FILENO) return fd;
    int copy = fcntl(fd, F_DUPFD_CLOEXEC, 3), saved = errno;
    close(fd); errno = saved; return copy;
}

static int transfer(int fd, void *data, size_t size, int writing) {
    char *p = data;
    while (size) {
        ssize_t n = writing ? send(fd, p, size, MSG_NOSIGNAL) : recv(fd, p, size, 0);
        if (n < 0 && errno == EINTR) continue;
        if (!n) { errno = writing ? EPIPE : ECONNRESET; return -1; }
        if (n < 0) return -1;
        p += n; size -= (size_t)n;
    }
    return 0;
}

static int address(dbld_store *s, const char *path, struct sockaddr_un *addr) {
    memset(addr, 0, sizeof *addr); addr->sun_family = AF_UNIX;
    if (!path || !*path || strlen(path) >= sizeof addr->sun_path)
        return dbld_fail(s, "invalid or overlong Unix socket path");
    strcpy(addr->sun_path, path); return 0;
}

static int package_row(const dbld_package *p, void *arg) {
    (void)arg;
    printf("%s\t%s\t%s\t%lld\n", p->name, p->version, p->sha256, (long long)p->size);
    return 0;
}

static int dispatch(dbld_store *s, const char *env, unsigned argc, char **argv) {
    char value[4096]; int rc;
    if (argc >= 2 && !strcmp(argv[0], "exec")) return dbld_env_exec(s, env, argv + 1);
    if (argc != 1) return dbld_fail(s, "invalid IPC operation arguments");
    if (!strcmp(argv[0], "list")) return dbld_env_search(s, env, package_row, NULL);
    if (!strcmp(argv[0], "root")) rc = dbld_env_root(s, env, value, sizeof value);
    else if (!strcmp(argv[0], "status")) rc = dbld_env_status(s, env, value, sizeof value);
    else if (!strcmp(argv[0], "backend")) rc = dbld_env_backend(s, env, value, sizeof value);
    else return dbld_fail(s, "unknown IPC operation: %s", argv[0]);
    if (!rc) puts(value);
    return rc;
}

static void request(int fd, const char *store, const char *env) {
    uint32_t header[3], reply = htonl(1);
    int rights[3] = {-1, -1, -1}; unsigned received = 0;
    union { struct cmsghdr align; char bytes[CMSG_SPACE(3 * sizeof(int))]; } control;
    struct iovec iov = {header, sizeof header};
    struct msghdr msg = {0};
    msg.msg_iov = &iov; msg.msg_iovlen = 1;
    msg.msg_control = control.bytes; msg.msg_controllen = sizeof control.bytes;
    /* Bound stalled/malformed clients before accepting a command. */
    struct timeval timeout = {5, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    ssize_t n;
    do { n = recvmsg(fd, &msg, MSG_CMSG_CLOEXEC); } while (n < 0 && errno == EINTR);
    if (n <= 0) goto done;
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
        if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
        size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        for (size_t i = 0; i < count; ++i) {
            int value; memcpy(&value, (char *)CMSG_DATA(c) + i * sizeof(int), sizeof value);
            if (received < 3) rights[received++] = value;
            else { close(value); received++; }
        }
    }
    if (received != 3 || (msg.msg_flags & (MSG_CTRUNC | MSG_TRUNC))) goto done;
    if ((size_t)n < sizeof header && transfer(fd, (char *)header + n, sizeof header - (size_t)n, 0)) goto done;
    unsigned size = ntohl(header[1]), argc = ntohl(header[2]);
    if (ntohl(header[0]) != IPC_MAGIC || !size || size > IPC_LIMIT || !argc || argc > IPC_ARGS) goto done;
    char data[IPC_LIMIT], *argv[IPC_ARGS + 1];
    if (transfer(fd, data, size, 0)) goto done;
    size_t offset = 0;
    for (unsigned i = 0; i < argc; ++i) {
        if (offset >= size) goto done;
        char *end = memchr(data + offset, 0, size - offset);
        if (!end) goto done;
        argv[i] = data + offset; offset = (size_t)(end - data) + 1;
    }
    if (offset != size || !*argv[0]) goto done;
    argv[argc] = NULL;
    for (int i = 0; i < 3; ++i) {
        rights[i] = above_stdio(rights[i]);
        if (rights[i] < 0) goto done;
    }
    for (int i = 0; i < 3; ++i) if (dup2(rights[i], i) < 0) goto done;
    for (int i = 0; i < 3; ++i) { close(rights[i]); rights[i] = -1; }
    dbld_store *s = NULL;
    if (!dbld_open(store, &s)) {
        int rc = dispatch(s, env, argc, argv);
        if (rc) fprintf(stderr, "DOMBuild IPC: %s\n", dbld_error(s));
        fflush(stdout); fflush(stderr);
        reply = htonl(rc ? 1 : 0); dbld_close(s);
    }
done:
    for (int i = 0; i < 3; ++i) if (rights[i] >= 0) close(rights[i]);
    transfer(fd, &reply, sizeof reply, 1);
}

int dbld_env_serve(dbld_store *s, const char *env, const char *path) {
    struct sockaddr_un addr; char root[4096];
    if (address(s, path, &addr) || dbld_env_root(s, env, root, sizeof root)) return -1;
    int listener = above_stdio(socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (listener < 0) return dbld_fail(s, "cannot create Unix socket: %s", strerror(errno));
    /* Never unlink an existing endpoint, including stale sockets and symlinks. */
    mode_t mask = umask(077);
    int rc = bind(listener, (struct sockaddr *)&addr, sizeof addr), saved = errno;
    umask(mask);
    if (rc) { close(listener); return dbld_fail(s, "cannot bind Unix socket: %s", strerror(saved)); }
    struct stat owned;
    if (lstat(path, &owned)) { close(listener); return dbld_fail(s, "cannot stat Unix socket"); }
    struct sigaction action = {0}, oldint, oldterm;
    action.sa_handler = stop_server; sigemptyset(&action.sa_mask);
    stopping = 0;
    sigaction(SIGINT, &action, &oldint); sigaction(SIGTERM, &action, &oldterm);
    rc = chmod(path, 0600);
    if (!rc) rc = listen(listener, 16);
    while (!rc && !stopping) {
        struct pollfd p = {listener, POLLIN, 0};
        int ready = poll(&p, 1, 200);
        if (ready < 0) { if (errno == EINTR) continue; rc = -1; break; }
        if (!ready) continue;
        int fd = above_stdio(accept4(listener, NULL, NULL, SOCK_CLOEXEC));
        if (fd < 0) { if (errno == EINTR) continue; rc = -1; break; }
        struct ucred peer; socklen_t len = sizeof peer;
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &len) || peer.uid != geteuid()) { close(fd); continue; }
        fflush(NULL);
        pid_t pid = fork();
        if (!pid) {
            close(listener);
            setpgid(0, 0);
            signal(SIGINT, SIG_DFL); signal(SIGTERM, SIG_DFL);
            request(fd, s->root, env); close(fd); _exit(0);
        }
        close(fd);
        if (pid < 0) { rc = -1; break; }
        setpgid(pid, pid);
        /* Serialized requests avoid sharing mutable environment operations. */
        for (;;) {
            pid_t done = waitpid(pid, NULL, WNOHANG);
            if (done == pid || (done < 0 && errno != EINTR)) break;
            if (stopping) {
                kill(-pid, SIGKILL);
                while (waitpid(pid, NULL, 0) < 0) if (errno != EINTR) break;
                break;
            }
            poll(NULL, 0, 20);
        }
    }
    saved = errno;
    close(listener);
    struct stat current;
    if (!lstat(path, &current) && current.st_dev == owned.st_dev && current.st_ino == owned.st_ino) unlink(path);
    sigaction(SIGINT, &oldint, NULL); sigaction(SIGTERM, &oldterm, NULL);
    return rc ? dbld_fail(s, "Unix IPC server failed: %s", strerror(saved)) : 0;
}

int dbld_env_connect(dbld_store *s, const char *path, char *const argv[]) {
    struct sockaddr_un addr;
    if (address(s, path, &addr)) return -1;
    char data[IPC_LIMIT]; unsigned argc = 0; size_t size = 0;
    if (!argv || !argv[0]) return dbld_fail(s, "IPC requires an operation");
    for (; argv[argc]; ++argc) {
        size_t n = strlen(argv[argc]) + 1;
        if (argc == IPC_ARGS || n > sizeof data - size) return dbld_fail(s, "IPC request too large");
        memcpy(data + size, argv[argc], n); size += n;
    }
    int fd = above_stdio(socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (fd < 0) return dbld_fail(s, "cannot create Unix IPC client: %s", strerror(errno));
    int rc = connect(fd, (struct sockaddr *)&addr, sizeof addr);
    uint32_t header[] = {htonl(IPC_MAGIC), htonl((uint32_t)size), htonl(argc)}, reply;
    if (!rc) {
        union { struct cmsghdr align; char bytes[CMSG_SPACE(3 * sizeof(int))]; } control = {0};
        struct iovec iov = {header, sizeof header}; struct msghdr msg = {0};
        msg.msg_iov = &iov; msg.msg_iovlen = 1; msg.msg_control = control.bytes; msg.msg_controllen = sizeof control.bytes;
        struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
        c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(3 * sizeof(int));
        int rights[] = {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}; memcpy(CMSG_DATA(c), rights, sizeof rights);
        ssize_t n;
        do { n = sendmsg(fd, &msg, MSG_NOSIGNAL); } while (n < 0 && errno == EINTR);
        rc = n <= 0 ? -1 : transfer(fd, (char *)header + n, sizeof header - (size_t)n, 1);
        if (!rc) rc = transfer(fd, data, size, 1);
        if (!rc) rc = transfer(fd, &reply, sizeof reply, 0);
    }
    int saved = errno; close(fd);
    if (rc) return dbld_fail(s, "Unix IPC connection failed: %s", strerror(saved));
    return ntohl(reply) ? dbld_fail(s, "remote environment operation failed") : 0;
}
