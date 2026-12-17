# DomPOD regression tests

Enable `DOMPOD_BUILD_TESTS` in a configured DOMWeave build and run CTest in
its `dompod` build directory. Assertions remain enabled for the test targets
in Release builds.

The focused unit tests cover:

- `test_util`: string/hash helpers, file round trips, buffered write errors
  using Linux `/dev/full`, and requested recursive-directory permissions.
- `test_storage`: image blobs, rejection of unsafe layer IDs, layer copying,
  snapshot overlap checks (including symlink aliases), and preservation of
  normal and dangling symlinks.
- `test_runtime`: rejection of unsafe container IDs before reading or deleting
  state, failed state persistence during create/start, child cleanup after a
  failed start, lifecycle state round trips, and interrupted process waits.

These tests use temporary directories and ordinary child processes; they do
not need root, network access, or container isolation support.

If the monorepo's vendored dependencies are unavailable, these three tests can
also be compiled against installed OpenSSL, nlohmann-json, fmt, and spdlog:

```sh
# Run from dompod/. Keep assertions enabled, including for optimized builds.
mkdir -p /tmp/dompod-tests
c++ -std=c++20 -UNDEBUG -Iinclude tests/unit/test_util.cpp \
    src/util/file.cpp src/util/string.cpp -lcrypto -o /tmp/dompod-tests/test_util
c++ -std=c++20 -UNDEBUG -Iinclude tests/unit/test_storage.cpp \
    src/util/file.cpp src/image/storage.cpp src/storage/layer.cpp \
    src/storage/overlay.cpp -lfmt -lspdlog -o /tmp/dompod-tests/test_storage
c++ -std=c++20 -UNDEBUG -Iinclude tests/unit/test_runtime.cpp \
    src/util/file.cpp src/util/logging.cpp src/runtime/container.cpp \
    src/runtime/process.cpp -lfmt -lspdlog -o /tmp/dompod-tests/test_runtime
/tmp/dompod-tests/test_util
/tmp/dompod-tests/test_storage
/tmp/dompod-tests/test_runtime
```

Passing these tests does not establish OCI isolation or registry support.
Several current implementations remain placeholders: `Container::start`
executes a host process without setting up namespaces/rootfs isolation,
`Distribution::pull`/`push` only validate references, and `OverlayFS::mount`
only creates the target directory. The integration test executables currently
print skip messages rather than exercising these features.
