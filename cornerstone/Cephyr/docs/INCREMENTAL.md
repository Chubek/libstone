# Incremental generation cache

Status: **library only, not wired into the driver** at revision
`de4e2401edde52450892424525fa23e0c65b2d9a`. This document records what the
cache actually does, what it does *not* do, and how to verify both.

Evidence paths are relative to `cornerstone/Cephyr/`.

---

## 1. What the cache is

`cephyr::Cache` (`include/cephyr/cache.hpp:24-37`) is a small, multiprocess-safe
key/value store for **generated source trees**. A value is a
`std::map<std::string, std::string>` of relative path to UTF-8 text
(`include/cephyr/cache.hpp:15`). It is not a compiler object cache and it does
not cache preprocessed output, MIR, objects or archives.

The header states the contract (`include/cephyr/cache.hpp:17-23`):

* each fingerprint (1..511 bytes) identifies one checksummed record;
* writers stage and atomically replace complete trees;
* an empty directory disables caching silently;
* unsafe paths, corrupt records and storage failures warn and behave as misses;
* new files and directories are private;
* **there is no eviction policy**.

## 2. Key inputs: the cache hashes nothing

This is the single most important audit result.

`Cache::get`/`Cache::put` take an **opaque caller-supplied key**. The only
validation is length: empty keys and keys longer than 511 bytes are bypassed
with a `cephyr.cache` warning (`src/cache.cpp:412-423`). The cache never reads
the source file, the target triple, the configuration, the compiler version or
the pass list, and it never computes a hash.

Consequences:

* "identical inputs hit" is true only if the *caller* derives an identical
  fingerprint string;
* "changed source/target/config misses" is true only if the caller's
  fingerprint includes those inputs;
* the cache cannot detect a stale entry whose key was computed from an
  incomplete input set.

The only key shape that exists in the repository is illustrative, in the
existing unit test: `archon-native:<64 hex chars>`
(`tests/cache.cpp:72-77`). No production call site computes such a key.

### 2.1 The driver never calls the cache

* `src/main.cpp:454-455` parses `--cache` / `--no-cache` into
  `opts.use_cache`.
* `src/main.cpp:694-695` copies that into `config.cache_enabled`.
* `config.cache_enabled` is declared at `include/cephyr/config.hpp:79` and
  parsed from TOML at `src/config.cpp:1039-1041`.
* **Nothing reads `config.cache_enabled`.** A repository-wide search finds only
  the declaration, the TOML parse and the CLI assignment.
* There is no `cephyr::Cache` instantiation in `src/cli.cpp`, `src/main.cpp` or
  any other driver translation unit. The only instantiations are in
  `tests/cache.cpp`.

Therefore `--cache` and `--no-cache` are accepted compatibility switches with
no observable effect, and `$XDG_CACHE_HOME/cephyr` is never created by a
compilation. This is verified by
`tests/test_incremental_cache.py::DriverObservable`.

### 2.2 Default cache path

`src/config.cpp:974-982` computes the default path as
`$XDG_CACHE_HOME/cephyr` when `XDG_CACHE_HOME` is absolute, otherwise
`$HOME/.cache/cephyr`. `[paths] cache_path` overrides it
(`src/config.cpp:457`, `:476`). `Cephyr.toml:15-16` documents that an empty
`cache_path` disables storage. Because of §2.1 this path is currently computed
but unused by the driver.

## 3. On-disk schema

### 3.1 Record location

`src/cache.cpp:339-370` hex-encodes the whole key and never truncates it. For a
key of at most 120 bytes the record is a single file:

```
<cache_dir>/record-<hex(key)>
```

Longer keys are split into 240-hex-character components under nested
`keys-<component>/` directories, with the final component named
`record-<component>`. Because the full key is encoded, two distinct keys can
never alias to one file.

### 3.2 Record bytes (`src/cache.cpp:163-205`)

All integers are little-endian.

| Field | Size | Meaning |
| --- | --- | --- |
| magic | 8 | `CEPHYRC1` (`src/cache.cpp:24`) |
| key size | u32 | length of the fingerprint |
| file count | u32 | number of generated files |
| content bytes | u64 | sum of all file content lengths |
| key | key size | the fingerprint itself |
| per file | u32 + u64 + path + content | path length, content length, path, content |
| CRC-32 | u32 | CRC-32 of every preceding byte |

Limits (`src/cache.cpp:25-30`): at most 4096 files, 256 MiB of content,
16 KiB per path, 64 MiB of paths in total, and a derived maximum record size.
Paths must be relative, must not contain `..`, `.`, a leading `/`, a trailing
`/`, backslashes, control characters or a `:` in the first component
(`src/cache.cpp:85-107`). Contents must be valid UTF-8
(`src/cache.cpp:176-177`) — binary artifacts cannot be cached.

### 3.3 Read validation order (`src/cache.cpp:207-254`)

1. total size within bounds;
2. magic matches, otherwise `wrong record format version`;
3. declared counts within limits;
4. **stored key equals the requested key**, otherwise
   `record fingerprint mismatch` (`:222-223`);
5. per-file limits, path safety, UTF-8 validity, no duplicate paths;
6. declared content total equals the sum actually read and exactly four bytes
   remain;
7. **CRC-32 matches**, otherwise `record checksum mismatch` (`:250-252`).

Any failure throws `InvalidRecord`, which `Cache::get` converts into a warning
plus a miss (`src/cache.cpp:471-476`). A damaged record is never returned as
data and never aborts the build.

### 3.4 Write path (`src/cache.cpp:372-399`)

`put` serialises first, so an invalid payload is rejected before any file is
touched. It then:

1. creates `.writing-<pid>-<counter>` with `O_CREAT|O_EXCL` and mode 0600;
2. writes the whole record, retrying on `EINTR`;
3. `fsync`s the staging file;
4. `renameat`s it over `record-<hex>`;
5. `fsync`s the directory;
6. unlinks the staging file on any exception.

Readers therefore observe either the previous complete record or the new one,
never a partial write (`src/cache.cpp:455-459`).

### 3.5 Trust checks (`src/cache.cpp:281-293`)

The cache directory, key directories and record files must be regular files or
directories owned by the effective user, must not be group/world writable, and
must not be symlinks. Records must have a single link. Violations disable the
cache with a `cephyr.cache` warning rather than trusting the data.

## 4. Invalidation

There is exactly one invalidation mechanism: **a different key is a different
record**. There is no mtime check, no dependency scan, no compiler-version
stamp, no size check and no eviction. A key that is recomputed identically
returns the stored tree forever; a key that changes misses once and is then
repopulated.

## 5. Named failure modes

| ID | Failure | Behaviour | Evidence |
| --- | --- | --- | --- |
| F1 | Cache not wired into the driver | `--cache`/`--no-cache` and `cache_enabled` are inert; no cache directory is created | `src/main.cpp:454-455`, `:694-695`; no `Cache` call site in `src/` |
| F2 | Caller derives an incomplete fingerprint | Stale generated tree is returned as a hit; the cache cannot detect it | `src/cache.cpp:222-223` only compares key strings |
| F3 | Bit rot / partial media write | Warned miss (`record checksum mismatch`), then rebuild | `src/cache.cpp:250-252`, `:471-476` |
| F4 | Truncated or oversized record | Warned miss (`invalid record size` / `truncated cache record`) | `src/cache.cpp:209-210`, `:460-461`, `:467` |
| F5 | Record swapped from another key | Warned miss (`record fingerprint mismatch`) | `src/cache.cpp:222-223` |
| F6 | Unsafe generated path or non-UTF-8 content | `put` rejected, previous complete record preserved | `src/cache.cpp:174-177`, `:395-398` |
| F7 | Symlinked, hard-linked, foreign-owned or group/world-writable cache node | Cache disabled with a warning; nothing is trusted | `src/cache.cpp:281-293`, `:426-439` |
| F8 | Empty or oversized key | Bypass with a warning (`empty generation fingerprint`, `key limit`) | `src/cache.cpp:412-423` |
| F9 | Storage failure (ENOSPC, EACCES, rename across devices) | `write failed` warning; build continues without the cache | `src/cache.cpp:485-489` |
| F10 | Concurrent writers to one key | Last rename wins; readers see a complete snapshot | `src/cache.cpp:372-399`, `:455-459` |
| F11 | Unbounded growth | No eviction; the cache grows until deleted manually | `include/cephyr/cache.hpp:23` |
| F12 | Parent directories created with the process umask | Only the final cache directory is forced to 0700; intermediate parents created by `create_directories` are not re-validated | `src/cache.cpp:316-333` |
| F13 | File count / size limits exceeded | `put` rejected with a warning | `src/cache.cpp:168-190` |

F11 and F12 are residual risks, not defects in the tested contract. F1 is the
reason no driver-level cache hit can be observed today.

## 6. Verification

### 6.1 Existing C++ unit test

`tests/cache.cpp` (registered as `cephyr.cache`, `CMakeLists.txt:363-365`)
covers: silent disable, hit/miss, key change, invalid replacement, permissions,
symlink and hard-link substitution, corruption, key limits, and two-process
contention. It asserts internally and reports only a process exit status.

### 6.2 Python audit test

```
python3 tests/test_incremental_cache.py --cephyr build/cephyr-profiles-make/cephyr
```

`DriverObservable` (always runs):

* `--cache` and `--no-cache` are accepted and produce byte-identical objects;
* the driver does not create `$XDG_CACHE_HOME/cephyr`;
* `cache_enabled` / `[paths] cache_path` parse but are inert;
* identical source gives identical objects, changed source and changed
  `--target` give different objects — the determinism a future key must cover.

`CacheLibrary` compiles a probe against the real `src/cache.cpp` and
`src/diagnostics.cpp` and asserts:

* a hit returns the exact stored tree and the record exists at
  `<cache>/record-<hex(key)>`;
* an ordinary miss is silent;
* a changed key misses while other keys still hit;
* a corrupted CRC byte yields a warned miss containing `checksum mismatch`, and
  a subsequent `put` rebuilds a record that then hits;
* a truncated record is a warned miss and is rebuilt;
* an invalid payload does not destroy the previous entry;
* an oversized key bypasses with a warning;
* an empty directory is a silent disable;
* records and the cache directory are not group/world accessible.

The class skips with an explicit message if no C++ compiler is available
(`--cxx`, `$CXX`, the build directory's `CMakeCache.txt`, or `c++`/`g++`/
`clang++` on `PATH`).

### 6.3 Properties that are NOT observable

These cannot be tested through the driver at this revision and are therefore
not claimed:

1. a driver-level cache **hit** (no cache call site, no debug/stat flag);
2. a driver-level cache **miss** after a source, target or config change;
3. driver reuse of a corrupted entry (the driver never reads one);
4. any timing or work-skipping benefit of the cache;
5. the actual fingerprint recipe, because none exists in production code.

## 7. Standalone configure

A standalone Cephyr configure does work, but it needs more than
`-DCEPHYR_BUILD_TESTS=OFF`.

### 7.1 Verified command

```
cmake -S cornerstone/Cephyr -B <dir> \
  -DCMAKE_BUILD_TYPE=Release \
  -DCEPHYR_BUILD_TESTS=OFF \
  -DCEPHYR_INSTALL_PYTHON=OFF \
  -DCEPHYR_PREBUILT_RUNTIME_ROOT=/mnt/nvme/libstone/build/cephyr-mir-runtime
```

Result: exit 0, "Configuring done / Generating done". The prebuilt root must
contain `AMD64`, `AArch64` and `RISCV64IM` subdirectories, each with `crt0.o`
and `libc.a`.

Without `CEPHYR_PREBUILT_RUNTIME_ROOT` the same command fails at configure time:

```
CMake Error at cmake/NativePackages.cmake:42 (message):
  Packaging aarch64-linux-gnu libc requires aarch64-linux-gnu-gcc.  Set
  CEPHYR_PACKAGE_CC_AArch64 or supply CEPHYR_PREBUILT_RUNTIME_ROOT.
```

### 7.2 Required options and inputs

| Requirement | Why | Evidence |
| --- | --- | --- |
| Linux host | driver is Linux-only | `CMakeLists.txt:13-15` |
| CMake ≥ 3.20 | project minimum | `CMakeLists.txt:1` |
| Python ≥ 3.10 | Archon/catalog generation | `CMakeLists.txt:72` |
| Perl | generator support | `CMakeLists.txt:80` |
| pkg-config + `yaml-0.1` | required dependency | `CMakeLists.txt:81-82` |
| `third_party/valijson` | required headers | `CMakeLists.txt:83-85` |
| `nlohmann/json.hpp` | required headers | `CMakeLists.txt:86-90` |
| sibling `sandstone/sandslab`, `blackstone`, `moonstone/syren`, `weighstone`, `cornerstone/Archon` | added as subdirectories | `CMakeLists.txt:17-66` |
| `CEPHYR_PREBUILT_RUNTIME_ROOT`, or cross `gcc` for `aarch64-linux-gnu` and `riscv64-linux-gnu` | target CRT/libc packaging | `cmake/NativePackages.cmake:33-49`, `:55-59` |

Options:

| Option | Default | Effect |
| --- | --- | --- |
| `CEPHYR_BUILD_TESTS` | `ON` | enables `enable_testing()` and test targets |
| `CEPHYR_INSTALL_PYTHON` | `ON` | installs in-process Python bindings |
| `CEPHYR_ENABLE_MOONSTONE` | `OFF` | optional Moonstone analyses |
| `CEPHYR_PREBUILT_RUNTIME_ROOT` | empty | reuse prebuilt `crt0.o`/`libc.a` |
| `CEPHYR_PACKAGE_CC_<arch>` | auto-detected | per-arch bootstrap compiler |
| `CEPHYR_ARCHVIRT_EXECUTABLE` | empty | optional guest tests |

There is **no** option to disable the native tool packaging:
`cmake/NativeTools.cmake` declares none, and `NativePackages.cmake` always
packages all three architectures. "Tools off" is therefore not available
standalone; the prebuilt runtime root is the supported way to avoid cross
compilers.

## 8. Recommendations (not implemented here)

1. Wire `Cache` into the driver behind `config.cache_enabled`, or delete the
   flags so the interface stops implying a feature that does not exist.
2. Define the fingerprint explicitly (source bytes, target triple, ABI, pass
   list, compiler version, relevant config keys) and document it next to the
   key computation.
3. Add an eviction or size bound before enabling the cache by default (F11).
4. Validate intermediate parent directories, or create the whole chain with
   0700, so F12 cannot occur.
