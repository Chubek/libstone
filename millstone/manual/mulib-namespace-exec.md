# Namespace executable launcher

Define `MULIB_IMPL_NAMESPACE_EXEC` in one C translation unit with
`_GNU_SOURCE`, then include `mulib-namespace-exec.h`. The implementation
supports native little-endian Linux x86-64 and AArch64. It needs the modern
Linux mount API, pidfds, `close_range`, seccomp, and access to user, mount,
PID, IPC, and UTS namespaces.

The caller supplies a mount plan, a working directory, ordered executable
candidates, argument and environment arrays, a standard-descriptor mask, and
a network mode. Mount paths and mount sources are caller-selected grants.
Start with `MULIB_NS_EXEC_INIT`; `mulib_ns_exec_start` creates a gated child.
The host may apply additional policy to that child before
`mulib_ns_exec_release`. `MULIB_NS_EXEC_NET_FILTERED` requires the caller to
install an external policy before release; the kernel wrapper restricts the
command to IPv4 and IPv6 sockets and local connection-oriented socketpairs.

Poll `startup` for setup or exec errors, then `pidfd` for termination.
`mulib_ns_exec_wait` returns a `waitpid`-compatible status, while
`mulib_ns_exec_cancel` kills and reaps a launch in progress. The caller must
own the child wait and keep the input data stable until the gated child
starts. See [ArchBox](../../cornerstone/ArchBox/) for a complete consumer.
