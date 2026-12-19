#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#define MULIB_ENABLE_PIDWATCH
#define MULIB_ENABLE_UVLOOP
#include "mulib-pidwatch.h"
#include "mulib-util-linux.h"
#include "mulib-uvloop.h"
#include <assert.h>
#include <signal.h>
#include <stdlib.h>
static int mounts(void *ctx, const char *src, const char *dst, const char *fs,
                  const char *opts) {
  (void)src;
  (void)opts;
  if (dst && fs && !strcmp(dst, "/"))
    (*(int *)ctx)++;
  return 0;
}
static int tag(void *ctx, const char *name, const char *value, size_t len) {
  if (!strcmp(name, "TYPE") && len >= 4 && !memcmp(value, "ext2", 4))
    *(int *)ctx = 1;
  return 0;
}
static void storage(void) {
  int found = 0;
  assert(!mulib_mount_walk("/proc/self/mountinfo", mounts, &found) && found);
  char file[] = "/tmp/mulib-boot-XXXXXX";
  int fd = mkstemp(file);
  assert(fd >= 0);
  assert(!ftruncate(fd, 1024 * 1024));
  found = 0;
  assert(mulib_blkid_probe(file, tag, &found) == 1 && !found);
  /* Minimal ext2 signature in a private sparse file. */
  unsigned char magic[] = {0x53, 0xef};
  assert(pwrite(fd, magic, 2, 1024 + 56) == 2);
  int rc = mulib_blkid_probe(file, tag, &found);
  close(fd);
  unlink(file);
  assert(!rc && found);
}
static void event(mulib_uvwatch_t *w, int flags, void *ctx) {
  assert(flags == *(int *)ctx);
  *(int *)ctx = -1;
  mulib_uv_close(w);
}
static void wake(mulib_uvwatch_t *w, int flags, void *ctx) {
  (void)ctx;
  assert(!flags);
  mulib_uv_close(w);
  assert(!raise(SIGUSR1));
}
int main(void) {
  storage();
  uv_loop_t loop;
  assert(!uv_loop_init(&loop));
  mulib_uvwatch_t timer = {0}, sig = {0}, child = {0};
  int signo = SIGUSR1, ready = UV_READABLE;
  pid_t pid = fork();
  assert(pid >= 0);
  if (!pid) {
    for (;;)
      pause();
  }
  int fd = mulib_pidwatch_open(pid);
  if (fd < 0) {
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    perror("pidfd_open");
    return 1;
  }
  siginfo_t info;
  assert(!mulib_pidwatch_collect(fd, 0, &info));
  assert(
      !mulib_uv_watch(&loop, &child, UV_POLL, fd, UV_READABLE, event, &ready));
  assert(!mulib_pidwatch_signal(fd, SIGKILL));
  assert(!mulib_uv_watch(&loop, &sig, UV_SIGNAL, SIGUSR1, 0, event, &signo));
  assert(!mulib_uv_watch(&loop, &timer, UV_TIMER, 1, 0, wake, NULL));
  assert(mulib_uv_watch(&loop, &timer, UV_TIMER, 1, 0, wake, NULL) ==
         UV_EINVAL);
  alarm(5);
  assert(!uv_run(&loop, UV_RUN_DEFAULT));
  alarm(0);
  assert(!sig.handle && !timer.handle && !child.handle && ready == -1 &&
         signo == -1);
  assert(mulib_pidwatch_collect(fd, 0, &info) == 1 && info.si_pid == pid &&
         info.si_code == CLD_KILLED && info.si_status == SIGKILL);
  close(fd);
  assert(!uv_loop_close(&loop));
  return 0;
}
