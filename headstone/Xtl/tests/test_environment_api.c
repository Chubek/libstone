#define _POSIX_C_SOURCE 200809L
#include <tcl.h>
#include "xtl_tcl_environment.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); \
    exit(EXIT_FAILURE); \
} } while (0)

int main(void) {
    CHECK(Tcl_FindExecutable(NULL) != NULL);
    CHECK(Tcl_GetNameOfExecutable() == NULL);
    CHECK(setenv("PATH", "/bin:/usr/bin", 1) == 0);
    CHECK(Tcl_FindExecutable("sh") != NULL);
    CHECK(strcmp(Tcl_GetNameOfExecutable(), "/bin/sh") == 0);
    Tcl_FindExecutable("xtl-nonexistent-executable-9d384");
    CHECK(Tcl_GetNameOfExecutable() == NULL ||
          *Tcl_GetNameOfExecutable() == '\0');
    Tcl_FindExecutable("/nonexistent/explicit-name");
    CHECK(strcmp(Tcl_GetNameOfExecutable(), "/nonexistent/explicit-name") == 0);
    Tcl_FindExecutable(NULL);
    CHECK(strcmp(Tcl_GetNameOfExecutable(), "/nonexistent/explicit-name") == 0);

    Tcl_SetErrno(ENOENT);
    CHECK(Tcl_GetErrno() == ENOENT);
    CHECK(strcmp(Tcl_ErrnoId(), "ENOENT") == 0);
    CHECK(Tcl_ErrnoMsg(ENOENT) != NULL);

    char *cwd = getcwd(NULL, 0);
    CHECK(cwd != NULL);
    Tcl_Interp *interp = Tcl_CreateInterp();
    CHECK(interp != NULL);
    Tcl_DString ds;
    CHECK(Tcl_GetCwd(interp, &ds) != NULL);
    CHECK(strcmp(Tcl_DStringValue(&ds), cwd) == 0);
    Tcl_DStringFree(&ds);
    CHECK(Tcl_Chdir("/") == 0);
    CHECK(Tcl_GetCwd(interp, &ds) != NULL);
    CHECK(strcmp(Tcl_DStringValue(&ds), "/") == 0);
    Tcl_DStringFree(&ds);
    CHECK(Tcl_Chdir(cwd) == 0);
    free(cwd);
    CHECK(Tcl_Chdir("/xtl-no-such-directory-9d384") == -1);
    CHECK(Tcl_GetErrno() == ENOENT);
    CHECK(Tcl_GetHostName() != NULL);

    char assignment[] = "XTL_ENV_TEST_9D384=first=value";
    CHECK(Tcl_PutEnv(assignment) == 0);
    memset(assignment, 'x', sizeof(assignment) - 1);
    CHECK(strcmp(getenv("XTL_ENV_TEST_9D384"), "first=value") == 0);
    CHECK(Tcl_PutEnv("XTL_ENV_TEST_9D384=") == 0);
    CHECK(strcmp(getenv("XTL_ENV_TEST_9D384"), "") == 0);
    CHECK(Tcl_PutEnv(NULL) == 0);
    CHECK(Tcl_PutEnv("invalid") == 0);
    unsetenv("XTL_ENV_TEST_9D384");

    struct stat st;
    CHECK(Tcl_Access("/", F_OK) == 0);
    CHECK(Tcl_Stat("/", &st) == 0 && S_ISDIR(st.st_mode));
    CHECK(Tcl_Stat("/xtl-no-such-file-9d384", &st) == -1);
    CHECK(Tcl_GetErrno() == ENOENT);
    Tcl_DeleteInterp(interp);
    return 0;
}
