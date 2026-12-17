# ArchBox eBPF backend

The namespace backend builds without Clang or libbpf. CMake enables the
eBPF backend by default when it finds libbpf 1.x and a BPF-capable Clang.
Use `-DARCHBOX_ENABLE_EBPF=ON` to require it, or `OFF` to disable it.
Point `-DARCHBOX_BPF_CLANG=/path/to/clang` at a different compiler if needed.
ArchBox looks for its built-in policy next to `libarchbox` in
`archbox-policy/archbox.bpf.o`.

Build the object with a Clang that has the BPF target, Linux UAPI headers,
and libbpf headers, or pass `-DARCHBOX_PREBUILT_BPF=/path/to/archbox.bpf.o`
with a trusted prebuilt object from the same source that matches the target's
byte order. Neither `bpftool` nor `vmlinux.h` is needed.

```sh
clang -target bpf -O2 -g -c bpf/archbox.bpf.c -o archbox.bpf.o
```

On systems with multiarch UAPI headers, add the target-specific include
directory (for example `-I/usr/include/x86_64-linux-gnu`). Depend on both
`bpf/archbox.bpf.c` and `bpf/policy.h` when rebuilding the object.

Set `backend = "ebpf"` to opt in. The supervisor needs privileges to load
and attach cgroup BPF programs, and must be able to create, populate, kill,
and remove a leaf on cgroup v2 (Linux 5.14 or newer). `cgroup_parent` defaults
to `/sys/fs/cgroup`; set it to an existing trusted domain cgroup if a suitable
subtree has been delegated. The backend does not enable controllers, migrate
the supervisor, or modify its parent's existing BPF programs. Keep writable
cgroup mounts and directory descriptors out of the sandbox.

With `network = "filter"`, the built-in policy checks the IPv4 or IPv6 source
on ingress and destination on egress, including UDP. A matching blacklist
entry always denies the packet. A nonempty whitelist denies peers outside its
prefixes; an empty whitelist permits peers not on the blacklist. Plain
addresses are exact matches. IPv4-mapped IPv6 addresses and their CIDRs
(`/96` through `/128`) are normalized to IPv4. Denied packets can produce a
timeout rather than an immediate socket error. A local proxy is the peer
from the sandbox's perspective; this does not constrain the proxy's upstream
traffic. Packets on pre-existing sockets from outside the cgroup are not
covered, so the launcher's descriptor, namespace and syscall restrictions
are part of the policy. `network = "none"` uses the launcher's isolated
network namespace instead.

`bpf_plugins` lists trusted ELF objects to look up in `plugins/` under the
project's `.archbox` directory and the ArchBox home configuration directory.
The loader accepts only `cgroup/dev`, `cgroup/sock_create`,
`cgroup_skb/{ingress,egress}`, `cgroup/connect{4,6}`, and
`cgroup/sendmsg{4,6}` program sections, and attaches them only to the same
verified leaf. Objects with a global hook or a pinned map are rejected.
