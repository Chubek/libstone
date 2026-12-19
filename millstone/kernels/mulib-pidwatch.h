/** @file mulib-pidwatch.h
 * @brief Monitor, signal and reap Linux child processes using pidfds.
 * See manual/boot-tools.md for linkage and ownership.
 */
#ifndef MULIB_PIDWATCH_H
#define MULIB_PIDWATCH_H
#include <errno.h>
#ifdef __cplusplus
extern "C" {
#endif

#if defined(__linux__) && defined(MULIB_ENABLE_PIDWATCH)
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
/* Define _GNU_SOURCE before all headers. Requires Linux pidfd syscalls.
 * Caller owns the descriptor. Use only with children whose reaping is
 * exclusively controlled by this supervisor. */
static inline int mulib_pidwatch_open(pid_t pid) {
  if (pid <= 0) {
    errno = EINVAL;
    return -1;
  }
  return (int)syscall(SYS_pidfd_open, pid, 0u);
}
static inline int mulib_pidwatch_signal(int fd, int sig) {
  return (int)syscall(SYS_pidfd_send_signal, fd, sig, NULL, 0u);
}
/* 1 collected, 0 running, -1 errno. No implicit close. */
static inline int mulib_pidwatch_collect(int fd, int block, siginfo_t *out) {
  if (!out) {
    errno = EINVAL;
    return -1;
  }
  out->si_pid = 0;
  int rc;
  /* Linux UAPI P_PIDFD is 3, including on older libc headers. */
  do {
    rc = waitid((idtype_t)3, (id_t)fd, out, WEXITED | (block ? 0 : WNOHANG));
  } while (rc < 0 && errno == EINTR);
  if (rc < 0)
    return -1;
  return out->si_pid != 0;
}
#endif
#ifdef __cplusplus
}
#endif
#endif
