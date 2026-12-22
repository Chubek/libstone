# Local package metadata

This standalone C++20 facility parses local manifest metadata and resolves
exact, host-approved package identities into a deterministic dependency-first
order. It does not discover, download, install, import, register, or execute
packages. No compiler, CLI, build-system, or `\usepackage` integration is
provided. A host may use the result to select its own implementations and
register callbacks through the existing `Compiler::register_package` API.
That registration and its execution order remain the host's responsibility;
the compiler itself does not use this dependency graph.

Each UTF-8/ASCII-compatible manifest is a deliberately small line format:

```
# Lines starting with # are comments
package report@1.2
requires base@1.0
requires graphics@2
```

There must be exactly one `package` line; `requires` lines can appear before or
after it. Empty lines and CRLF are accepted. Other whitespace, fields and
inline comments are rejected. Names and versions consist only of ASCII letters,
digits, `_`, `-`, and `.` (1–64 bytes each). Versions are opaque exact strings:
there are no ranges, version ordering, platform conditions or alternative
dependencies. Duplicate dependencies and duplicate catalog identities are
errors. Multiple catalog versions can coexist, but selecting two versions of
one name is an error. Missing dependencies and cycles are errors. Roots and
dependencies are visited in identity-sorted order and shared dependencies are
emitted once.

Pass manifest contents to `parse_manifest`, or use `read_manifest` on an
explicitly selected local path. No paths from manifest contents are followed.
Input is capped at 65,536 bytes per manifest, 256 catalog entries, 64
dependencies per entry, 256 roots and 256 approved identities. The same
validation applies to programmatically constructed manifests. Errors throw
`std::runtime_error`; no partial resolution is returned.

**Trust boundary:** every selected exact identity, including transitive
dependencies, must be present in the caller's `approved` set. Approval is
explicit but is not authentication: names and versions do not verify manifest
or package contents. An attacker able to replace a manifest can alter its
dependency graph while keeping its identity. The caller must protect and review
the catalog, paths, and executable implementations, and must bind approved
identities to the actual code it invokes. Package callbacks execute with host
privileges; this facility is not a sandbox. File access is synchronous and
follows normal OS path/symlink rules: only pass trusted paths to ordinary local
files.

To run the standalone tests from the repository root:

```sh
mkdir -p /tmp/opencode/quoin-packages
c++ -std=c++20 -Wall -Wextra -pedantic quoinstone/packages/manifest.cpp \
  quoinstone/packages/manifest_test.cpp -o /tmp/opencode/quoin-packages/test
/tmp/opencode/quoin-packages/test /tmp/opencode/quoin-packages/manifest
```
