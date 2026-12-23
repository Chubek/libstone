# DOMBuild

Native Beeld build execution plus content-addressed package and environment services.

```sh
python dogfood/build_dombuild.py --build-dir /tmp/opencode/dombuild-build --jobs 6 --self-host
/tmp/opencode/dombuild-build/dombuild help
/tmp/opencode/dombuild-build/dombuild build --dry-run
```

Dependencies: C11/C++17, CMake 3.15+, Python 3, pkg-config, OpenSSL, SQLite, libcurl 7.85+, libarchive, and the pinned snapshots in `dombuild/vendored/` (Lua, globpp, dynalo, kaguya, CLI11, lmdbxx, libgit2), with a `third_party/` fallback via `-DDOMBUILD_USE_VENDORED=OFF`. Optional liblmdb, FUSE3 and D-Bus integrations are detected at configure time. Bindlets are enabled when selected in a monorepo build.

## Dependency recovery

Git acquisition uses `vendored/libgit2` by default, including detached revision
checkout, commit pinning, recursive submodules and registry `git+URL#revision`
sources. `dombuild git ls-remote URL` probes advertised HEAD without cloning.

Opt out with `dombuild acquire --git-backend git`, set
`DOMBUILD_GIT_BACKEND=git`, or compile with `-DDOMBUILD_WITH_LIBGIT2=OFF`
(`dogfood/build_dombuild.py --no-libgit2`). `dombuild git backend` reports the
selected transport. Direct Python-driver invocations locate the native binary
through `DOMBUILD_BIN`, `DOMBUILD_EXECUTABLE_PATH`, PATH, or standard in-tree
build directories. Missing native binaries produce an actionable error;
offline cache restores and dry runs require no Git transport.

The native backend default preserves explicit CMake/Meson/Ninja recipes that
do not declare native source metadata. Native dry-runs discover sources in the
checkout without creating staging trees or scan-output files.

`install.sh` bootstraps DOMBuild from its vendored sources, then runs `acquire`
against the composed manifests. A missing `third_party/` is supported:

- Existing dependency destinations are reused without fetching or replacement.
- Missing destinations are restored from the verified content-addressed pool,
  or fetched from the HTTPS Git origin declared in `DOMBuildPkg`.
- Git revisions and subdirectories are honored; `DOMBuildPkg.lock` pins commits.
- In-repository local packages are copied into missing destinations.
- `--offline` restores from cached sources and rejects network cache misses.

The installer keeps `DOMBuildPkg` intact. Explicit `scripts/make_pool.py` scans
retain remote origins and overlays when recording local sources, so deleting a
local checkout does not erase its recovery information. Local entries can carry
both `local` and `github`; the local source takes precedence while present.

## Persistent action cache

With liblmdb available, the Beeld action cache uses `vendored/lmdbxx/lmdb++.h`
and stores its index under `<cache-dir>/lmdb`. It provides transactional writes,
persistent hit/miss counters, bounded automatic map growth, last-use timestamps,
TTL/LRU eviction, and lazy migration of legacy flat-file records. Every hit
checks output digests; modified or deleted outputs invalidate the entry.
Transactions and map resizing are protected for parallel scheduler workers.

```sh
dombuild cache stats --cache-dir build/cache
dombuild cache gc 100000 2592000 --cache-dir build/cache
dombuild cache clear --cache-dir build/cache
```

`gc` takes a maximum entry count and optional maximum age in seconds. The C++
`LMDBCache` API also exposes a separate `acquisitions` metadata domain for callers;
the composed Python driver's source pool continues to use its JSON provenance
records. Set `-DDOMBUILD_WITH_LMDB=OFF` to use the legacy flat-file action cache.

Public boundaries:

- `include/dombuild.h`: build-engine C ABI.
- `include/dombuild/services.h`: package, registry, environment, and encryption C API.
- `DOMBuild`: installed/in-tree launcher; `DOMBUILD_BIN` selects an explicit executable.
- `dombuildctl`: pool status, verification, pruning, foreground watching, and `env` commands.

VenvFS IPC (Linux Unix-domain sockets):

```sh
dombuild env serve development "$XDG_RUNTIME_DIR/development.sock" --store /path/to/store
dombuildctl env connect "$XDG_RUNTIME_DIR/development.sock" -- exec tool --version
```

The socket also exposes `root`, `status`, `backend`, and `list`. Standard I/O is
passed through to remote commands; SIGINT/SIGTERM stops the foreground server.

Manual:

- [Package pool, registry, and VenvFS](../docs/DOMBuild/21-package-pool-registry-and-venvfs.md)
- [Initial implementation regiment](../docs/DOMBuild/22-initial-implementation-regiment.md)
- [Full manual](../docs/DOMBuild/README.md)
