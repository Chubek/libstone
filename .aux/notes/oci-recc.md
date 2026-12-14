Below are low-level building-block libraries and kernel interfaces I would consider for building **Matchbox**, especially if you want to stay close to OCI/runtime/image internals instead of depending on high-level container libraries.

## 1. OCI Image / Runtime Spec Handling

For OCI, you mostly need solid JSON handling, digesting, tar/layer handling, and spec structs.

### JSON

- **yyjson**
  - Very fast C JSON parser/writer.
  - Good for OCI manifests, image indexes, configs, and runtime specs.
  - C API, easy to wrap in C++.

- **simdjson**
  - Extremely fast JSON parsing.
  - Best if you mostly parse large registry responses or image indexes.
  - C++ oriented.

- **nlohmann/json**
  - Convenient, not as low-level/performance-oriented.
  - Good for prototypes or config manipulation.
  - Heavier than `yyjson`.

Recommendation: use **yyjson** for core C ABI-compatible internals.

---

## 2. Cryptography, Digests, and Verification

OCI relies heavily on content digests, usually SHA-256.

### Hashing

- **OpenSSL libcrypto**
  - SHA-256, SHA-512, HMAC, TLS primitives.
  - Widely available.
  - Also useful if you need certificate handling.

- **BoringSSL**
  - Good alternative if you want a smaller, modern crypto stack.
  - Less stable API guarantees than OpenSSL.

- **libsodium**
  - Excellent modern crypto library.
  - Less directly useful for OCI digest workflows, but great if you add signing or secure local metadata.

### Signature / Signing

If you later support image signing:

- **OpenSSL**
- **libgpgme**
- **libcosign is high-level**, so avoid if you want low-level control.
- For Sigstore-style verification, you may need custom implementation plus:
  - OpenSSL
  - protobuf libraries
  - Rekor transparency log HTTP handling

Recommendation: use **OpenSSL/libcrypto** for digest and TLS-adjacent functionality.

---

## 3. Compression and Decompression

OCI layers commonly use gzip, zstd, and sometimes xz.

- **zlib-ng**
  - Modern zlib replacement.
  - Good gzip/deflate support.
  - Faster than classic zlib.

- **zlib**
  - Maximum compatibility.
  - Available nearly everywhere.

- **libarchive**
  - Handles tar, gzip, xz, zstd, cpio, etc.
  - Slightly higher-level, but still a solid system building block.
  - Very useful for layer unpacking.

- **libzstd**
  - For zstd-compressed OCI layers.

- **liblzma / xz**
  - For xz-compressed artifacts if needed.

Recommendation:

- Use **libarchive** if you want one robust layer extraction backend.
- Use **zlib-ng + libzstd + your own tar reader/writer** if you want tighter control.

---

## 4. Tar and Filesystem Layer Handling

OCI image layers are tar archives. You need whiteout handling, permissions, symlinks, hardlinks, xattrs, and ownership metadata.

### Libraries

- **libarchive**
  - Best pragmatic option.
  - Handles tar edge cases, xattrs, sparse files, symlinks, hardlinks.
  - Can read/write multiple archive formats.

- **libtar**
  - Older and more limited.
  - Usually not recommended for modern OCI work.

### Linux APIs you will need directly

- `openat`
- `fstatat`
- `mkdirat`
- `linkat`
- `symlinkat`
- `readlinkat`
- `renameat2`
- `unlinkat`
- `mknodat`
- `fchownat`
- `fchmodat`
- `utimensat`
- `setxattr`
- `getxattr`
- `listxattr`
- `removexattr`

Recommendation: **libarchive + careful direct Linux filesystem syscalls**.

---

## 5. Registry Client: HTTP, TLS, Auth

OCI Distribution Registry API requires HTTP, TLS, redirects, bearer-token auth, chunked uploads, blob mounts, etc.

### HTTP Client

- **libcurl**
  - Best low-level practical choice.
  - Handles HTTPS, redirects, proxies, HTTP auth, resumable transfers.
  - Stable C ABI.

- **nghttp2**
  - HTTP/2 implementation.
  - Useful if you want lower-level HTTP/2 control.

- **llhttp**
  - HTTP parser only.
  - Useful if you build your own client/server transport.
  - More work than libcurl.

### TLS

- **OpenSSL**
- **mbedTLS**
- **wolfSSL**

If using libcurl, TLS can be delegated through libcurl’s backend.

Recommendation: use **libcurl** for the registry transport layer unless you intentionally want to build your own HTTP stack.

---

## 6. Local Content Store / CAS

A container engine needs content-addressed storage:

```text
blobs/sha256/<digest>
manifests/
indexes/
metadata/
snapshots/
```

### Embedded Databases

- **SQLite**
  - Excellent for local registry metadata, image refs, tags, blob metadata, cache indexes.
  - Reliable, portable, easy to inspect.

- **LMDB**
  - Very fast key-value store.
  - Great for content metadata and immutable mappings.
  - Less flexible than SQLite.

- **RocksDB**
  - Powerful, but heavy.
  - Usually overkill for a container runtime/toolchain.

Recommendation:

- Use **SQLite** for metadata.
- Use filesystem paths for actual blobs.
- Optionally use **LMDB** if you want a very fast CAS metadata index.

---

## 7. Filesystem Snapshots and Storage Drivers

For image unpacking and runtime rootfs construction.

### Kernel Facilities

- **overlayfs**
  - Most common.
  - Use directly with `mount(2)`.

- **btrfs**
  - Can do native snapshots and subvolumes.
  - Use `ioctl` APIs directly or via `libbtrfsutil`.

- **xfs reflinks**
  - Useful for copy-on-write style local storage.
  - Use `ioctl(FICLONE)`.

- **erofs**
  - Interesting for immutable compressed image formats.
  - More specialized.

### Libraries

- **libmount** from util-linux
  - Helpful for mount table parsing and mount operations.
  - Still relatively low-level.

- **libbtrfsutil**
  - For btrfs subvolume/snapshot management.

Recommendation:

- Implement an **overlayfs snapshotter** first.
- Add btrfs/reflink backends later.

---

## 8. Runtime Isolation: Namespaces

The runtime API will need direct Linux syscalls.

### Kernel APIs

- `clone3`
- `clone`
- `unshare`
- `setns`
- `pidfd_open`
- `pidfd_send_signal`
- `waitid`
- `prctl`
- `pivot_root`
- `chroot`
- `mount`
- `umount2`
- `sethostname`
- `setdomainname`

### Namespaces

- Mount namespace
- PID namespace
- UTS namespace
- IPC namespace
- Network namespace
- User namespace
- Cgroup namespace
- Time namespace, optional

### Library

- **libcap**
  - Linux capabilities management.

- **libcap-ng**
  - Easier API than raw `libcap`.

Recommendation: use direct syscalls with thin internal wrappers, plus **libcap-ng** for capabilities.

---

## 9. Cgroups

You need cgroup v2 support at minimum.

### Direct filesystem interface

Cgroup v2 is mostly controlled through files:

```text
/sys/fs/cgroup/<scope>/cgroup.procs
/sys/fs/cgroup/<scope>/memory.max
/sys/fs/cgroup/<scope>/cpu.max
/sys/fs/cgroup/<scope>/pids.max
/sys/fs/cgroup/<scope>/io.max
```

You can implement this directly.

### Libraries

- **libcgroup**
  - Exists, but not always ideal for modern cgroup v2-only designs.
  - I would not rely heavily on it.

- **systemd sd-bus / libsystemd**
  - Useful if integrating with systemd scopes.
  - Not required for standalone runtime.

Recommendation:

- Implement cgroup v2 directly.
- Optionally add systemd scope support through **libsystemd**.

---

## 10. Seccomp

For syscall filtering.

- **libseccomp**
  - Standard library for seccomp-bpf.
  - Used by container runtimes.
  - Essential if Matchbox wants OCI-compatible seccomp profiles.

Recommendation: use **libseccomp**.

---

## 11. AppArmor / SELinux

If you want MAC integration.

### AppArmor

- **libapparmor**
  - Profile loading and querying.

### SELinux

- **libselinux**
  - Label management.
  - Process/file contexts.

Recommendation:

- Make these optional build features.
- Start with seccomp/caps/cgroups first.

---

## 12. Networking

For runtime networking you can either integrate with CNI or implement simple primitives.

### Low-level Linux networking

Use netlink directly or through a library.

- **libnl**
  - Netlink library.
  - Can create veth pairs, bridges, routes, addresses, links.

- **libmnl**
  - More minimal netlink library.
  - Lower-level than libnl.

- **nftables/libnftnl**
  - For firewall/NAT rules.
  - Modern replacement for iptables internals.

- **libnftnl**
  - Low-level nftables netlink API.

### DNS

- **c-ares**
  - Async DNS resolver.
  - Useful but not mandatory.

Recommendation:

- Use **libmnl** if you want very low-level.
- Use **libnl** if you want faster implementation.
- Use **libnftnl** for NAT/firewalling.

---

## 13. Process Supervision and PTY Handling

For `matchbox-runtime.h`, exec sessions, logs, TTY, attach, etc.

### APIs

- `fork`
- `clone3`
- `execveat`
- `posix_openpt`
- `grantpt`
- `unlockpt`
- `ptsname_r`
- `epoll`
- `signalfd`
- `timerfd`
- `eventfd`
- `pidfd_*`

### Libraries

- **libev**
  - Small event loop.

- **libevent**
  - Mature event loop.

- **libuv**
  - More feature-rich, cross-platform-ish.
  - Heavier.

Recommendation:

- Use Linux primitives directly with `epoll`, `signalfd`, `pidfd`.
- Add a tiny internal event loop instead of pulling a large one unless needed.

---

## 14. OCI Runtime Bundle Generation

For generating OCI bundles:

```text
bundle/
  config.json
  rootfs/
```

Useful libraries:

- **yyjson**
  - Generate `config.json`.

- **libarchive**
  - Unpack layers into `rootfs`.

- **libmount**
  - Manage mount specs.

- **libcap-ng**
  - Capabilities.

- **libseccomp**
  - Seccomp profile conversion.

Recommendation: keep bundle generation as an internal library used by both the runtime API and `matchbundle`.

---

## 15. Lua Bindings

For `lmbox`.

### Lua implementation

- **Lua 5.4**
  - Standard, stable.

- **LuaJIT**
  - Fast, but less aligned with newest Lua semantics.
  - Maintenance and portability concerns.

### Binding generators

Since you expose an ISO C API, you can write bindings manually.

- Manual Lua C API bindings
  - Best control.
  - Stable and dependency-light.

- **sol2**
  - Nice C++ Lua binding library.
  - Higher-level, C++ only.

- **LuaBridge**
  - Lightweight C++ binding helper.

Recommendation: use **plain Lua C API** for a stable low-level binding layer.

---

## 16. Matchstick / DSL Parsing

For Matchstick files and `matchbuild` mini-DSL.

### Lexer/parser options

- **re2c**
  - Excellent lexer generator.
  - Produces fast C/C++ lexers.

- **Ragel**
  - State-machine compiler.
  - Good for protocols and DSLs.

- **ANTLR**
  - Powerful, but heavier and more high-level.

- **tree-sitter**
  - Great if you want editor integration and incremental parsing.
  - Could be useful for Matchstick linting.

- **PEGTL**
  - C++ PEG parser library.
  - Nice for custom grammars.

- **lex/yacc / flex/bison**
  - Classic approach.
  - Stable and common.

Recommendation:

- Use **re2c + bison** for a classic low-level compiler-like pipeline.
- Consider **tree-sitter** specifically for editor tooling and linting.

---

## 17. CLI Infrastructure

For `matchbuild` and `matchbundle`.

- **argp**
  - GNU argument parser.
  - Low-level, C-oriented.

- **getopt_long**
  - Simple and portable enough.

- **CLI11**
  - Nice C++ CLI parser, but somewhat higher-level.

- **docopt.cpp**
  - Declarative CLI parsing, higher-level.

Recommendation: use **getopt_long** if you want minimal dependencies.

---

## 18. Logging and Diagnostics

- **libsystemd journal**
  - If you want journald integration.

- **spdlog**
  - Popular C++ logging.
  - Higher-level, but practical.

- **fmt**
  - Formatting library used by spdlog.
  - Very useful in C++.

- Custom C logging layer
  - Better if you need stable ISO C API behavior.

Recommendation:

- Internally use **fmt** if C++ ergonomics matter.
- Expose errors through your own C ABI error model.

---

## 19. Error Handling and C ABI Design

For `include/matchbox`, design this carefully.

Suggested building blocks:

- Opaque handles:

```c
typedef struct mb_registry mb_registry_t;
typedef struct mb_image_builder mb_image_builder_t;
typedef struct mb_runtime mb_runtime_t;
```

- Explicit result enum:

```c
typedef enum {
    MB_OK = 0,
    MB_ERR_INVALID_ARGUMENT,
    MB_ERR_IO,
    MB_ERR_HTTP,
    MB_ERR_OCI,
    MB_ERR_PERMISSION,
    MB_ERR_UNSUPPORTED,
    MB_ERR_INTERNAL
} mb_result_t;
```

- Thread-local or handle-local error details:

```c
const char *mb_last_error(void);
const char *mb_registry_error(mb_registry_t *);
```

- Caller-owned vs library-owned memory rules.

Useful support libraries:

- **liburcu**
  - Read-copy-update primitives for concurrent registries/caches.

- **pthread**
  - Basic threading.

- **std::atomic**
  - C++ internals.

Recommendation: keep the C ABI minimal and stable; hide all C++ types.

---

## 20. Portable Build System and Dependency Discovery

- **CMake**
  - Common for C++ libraries.
  - Good for install/export targets.

- **Meson**
  - Very good for C/C++ system software.
  - Fast, clean dependency handling.

- **pkg-config**
  - Essential for C API consumers.

Recommendation:

- Use **Meson** if you prefer system-software style.
- Use **CMake** if you want maximum adoption.
- Always install `.pc` files for the C APIs.

---

# Recommended Core Dependency Set

If you want a practical, low-level foundation, I would start with this:

```text
yyjson
libcurl
OpenSSL/libcrypto
libarchive
zlib-ng
libzstd
SQLite
libseccomp
libcap-ng
libmount
libmnl or libnl
libnftnl
Lua 5.4
re2c
bison
pkg-config
```

For Linux runtime support, directly use:

```text
clone3
unshare
setns
mount
pivot_root
pidfd
epoll
signalfd
timerfd
eventfd
cgroup v2 filesystem API
overlayfs
xattrs
capabilities
seccomp
```

A clean architecture could be:

```text
libmatchbox-core
  JSON, digest, CAS, errors, logging, filesystem helpers

libmatchbox-registry
  OCI registry HTTP client, auth, push/pull

libmatchbox-image
  image builder, layer generation, tar handling, config/manifest generation

libmatchbox-snapshot
  overlayfs/btrfs/reflink snapshotters

libmatchbox-runtime
  OCI bundle creation, namespaces, cgroups, seccomp, capabilities, process supervision

libmatchbox-lua
  Lua bindings over the stable C API

CLI tools
  matchbuild
  matchbundle
```

For the first implementation, I would prioritize:

1. `yyjson`
2. `libcurl`
3. `OpenSSL`
4. `libarchive`
5. `SQLite`
6. `libseccomp`
7. `libcap-ng`
8. Direct Linux namespace/cgroup/mount syscalls

That gives you enough to build, pull, unpack, bundle, and run OCI images without relying on high-level container frameworks.