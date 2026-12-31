#ifndef ARCHLLD_IPC_H
#define ARCHLLD_IPC_H
#include <archlld/archlld.h>
#ifdef __cplusplus
extern "C" {
#endif
/* IPC channel is an exclusive local pipe capability, not a network listener.
   Calls on one channel are single-thread-affine. */
typedef struct archlld_ipc_channel archlld_ipc_channel;
typedef struct archlld_ipc_limits {
    size_t max_frame,max_inputs,max_requests;
    uint32_t timeout_ms;
    int allow_link;
} archlld_ipc_limits;
enum archlld_ipc_operation {
    ARCHLLD_IPC_PING=0, ARCHLLD_IPC_INSPECT=1, ARCHLLD_IPC_LINK=2,
    ARCHLLD_IPC_VIRTUAL_LOAD=3, ARCHLLD_IPC_VERIFY=4,
    ARCHLLD_IPC_SESSION_LINK=5, ARCHLLD_IPC_SESSION_HISTORY=6, ARCHLLD_IPC_SESSION_COMPARE=7,
    ARCHLLD_IPC_SESSION_FORK=8, ARCHLLD_IPC_SESSION_RESTORE=9
};
int archlld_ipc_available(void);
archlld_ipc_limits archlld_ipc_default_limits(void);
int archlld_ipc_pair(const archlld_ipc_limits*,archlld_ipc_channel** client,archlld_ipc_channel** server);
/* When available, consumes distinct nonnegative pipe descriptors, including on failure. */
archlld_ipc_channel* archlld_ipc_adopt(int read_fd,int write_fd,const archlld_ipc_limits*);
int archlld_ipc_read_fd(const archlld_ipc_channel*);
int archlld_ipc_write_fd(const archlld_ipc_channel*);
void archlld_ipc_close(archlld_ipc_channel*);
const char* archlld_ipc_error(const archlld_ipc_channel*);
/* Serves until peer close, request budget or error. Context stays caller-owned.
   Client may not ask the service to load a path, run code or run a script. */
int archlld_ipc_serve(archlld_ipc_channel*,archlld_context*);
/* Session must be opened locally by the owner; never accepts a remote path. */
int archlld_ipc_serve_session(archlld_ipc_channel*,archlld_context*,archlld_session*);
/* Returns 0 on success; error accessible on channel. Result uses ordinary
   archlld_result accessors and is caller-owned. No local context is required.
   Format applies to inspect/virtual load; proof to verify, options to link/base. */
int archlld_ipc_request(archlld_ipc_channel*,int operation,
    const archlld_input*,size_t,const archlld_options*,
    const char* format,const char* proof,archlld_result**);
/* Session operation metadata: name for link/history/fork/restore; revision
   and other_revision for compare; revision for fork/restore; expected_revision
   for optimistic restore. Other operation-specific fields must be zero/empty. */
int archlld_ipc_session_request(archlld_ipc_channel*,int operation,
    const archlld_input*,size_t,const archlld_options*,const char* name,
    uint64_t revision,uint64_t other_revision,uint64_t expected_revision,archlld_result**);
#ifdef __cplusplus
}
#endif
#endif
