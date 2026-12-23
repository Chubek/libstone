/* QBE assembly -> ELF object for distributions without bundled Keystone. */
#define _POSIX_C_SOURCE 200809L
#include <spawn.h>
#include <sys/wait.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
extern char **environ;

int ts_native_assemble (const char *assembly, const char *object)
{
  char *args[] = {TS_AS, "--64", "-o", (char *) object,
                  (char *) assembly, NULL};
  pid_t pid;
  int error = posix_spawn (&pid, TS_AS, NULL, NULL, args, environ);
  if (error) {
    fprintf (stderr, "termscript: assembler: %s\n", strerror (error));
    return 1;
  }
  int status;
  while (waitpid (pid, &status, 0) < 0)
    if (errno != EINTR) { unlink (object); return 1; }
  if (!WIFEXITED (status) || WEXITSTATUS (status)) {
    unlink (object);
    return 1;
  }
  return 0;
}
