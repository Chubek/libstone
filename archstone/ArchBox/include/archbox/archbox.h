#ifndef ARCHBOX_ARCHBOX_H
#define ARCHBOX_ARCHBOX_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ARCHBOX_ABI_VERSION 1u
#define ARCHBOX_API __attribute__((visibility("default")))

typedef enum archbox_error {
    ARCHBOX_OK = 0,
    ARCHBOX_INVALID_ARGUMENT = 1,
    ARCHBOX_CONFIG_ERROR = 2,
    ARCHBOX_LAUNCH_ERROR = 3,
    ARCHBOX_COMMAND_NOT_FOUND = 4,
    ARCHBOX_COMMAND_NOT_EXECUTABLE = 5
} archbox_error;

enum {
    /* Reject profiles that request Lua scripts or native/eBPF plugins. */
    ARCHBOX_DISABLE_ADDONS = 1u << 0
};

typedef struct archbox_options {
    size_t size;
    uint32_t flags;
    /* Starting directory for profile discovery; NULL uses the current directory.
       Does not change the command's working directory. */
    const char *project_directory;
} archbox_options;

#define ARCHBOX_OPTIONS_INIT {sizeof(archbox_options), 0, NULL}

typedef struct archbox_exit_status {
    int exit_code;
    int signal_number;
} archbox_exit_status;

ARCHBOX_API unsigned archbox_abi_version(void);

/* A synchronous launch with an exec-style NULL-terminated argv. options may
   be NULL. The child status is written only on ARCHBOX_OK; a nonzero child
   exit code is a successful launch. signal_number is zero for a normal exit.
   The diagnostic buffer is optional and is always terminated when capacity
   is nonzero. The caller must not reap children belonging to this operation.
   Profile discovery uses the caller's environment; do not mutate it during
   a launch. Enabled native plugins execute in the caller's process. */
ARCHBOX_API archbox_error archbox_run(const archbox_options *options,
                                     const char *const *argv,
                                     archbox_exit_status *status,
                                     char *diagnostic, size_t capacity);

ARCHBOX_API archbox_error archbox_init_local(const char *project_directory,
                                            char *diagnostic, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif
