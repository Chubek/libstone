# Custom shebang / executable format SDK

The existing `mulib-shebang.h` and `mulib-shebang-sh.h` remain unchanged.
These thirteen standalone headers implement building blocks for an ExecStone-style
loader. They are C11 static-inline APIs with C++17-compatible declarations.

| Kernel | Main API |
|---|---|
| shebang-probe | `mulib_shebang_dispatch`: offset/mask magic matching |
| shebang-line | `mulib_shebang_parse_line`: alternate single-line syntax |
| shebang-split | `mulib_shebang_split`: literal argument lexer |
| shebang-header | `mulib_shebang_parse_custom`: configurable multiline syntax |
| shebang-constraint | `mulib_shebang_constraint`: version conjunction |
| shebang-registry | `mulib_shebang_resolve`: versioned trusted interpreter registry |
| shebang-policy | `mulib_shebang_check_policy`: fail-closed enforcement negotiation |
| shebang-argv | `mulib_shebang_make_argv`: explicit interpreter invocation |
| shebang-env | `mulib_shebang_make_env`: allowlisted explicit environment |
| shebang-binfmt | `mulib_shebang_binfmt_encode`: Linux registration records |
| shebang-source | `mulib_shebang_read_fd`: bounded descriptor reads and payload slicing |
| shebang-cachekey | `mulib_shebang_cachekey`: SHA-256 compilation/cache identity |
| shebang-launch | `mulib_shebang_prepare`, `mulib_shebang_execute`, `mulib_shebang_spawn` |

## Default grammar

```text
#%EXEC 1
# runtime: sh
# version: >=1.0.0,<2.0.0
# args: -e
# mode: interpret
# env.LANG: C
#%END
echo hello
```

All lines in the header require LF (CRLF accepted); the header must fit in
8192 bytes and begin/end at the specified exact marker lines.
The host can supply alternate begin/end markers and directive prefixes.
Directive keys are exact, duplicates and unknown directives are errors.
The only mandatory field is `runtime` (a registry identifier, never a path).
`version` is a comma-separated conjunction of SemVer comparisons; absence
means any version. `args` uses literal quoting and escaping, never shell
expansion. `mode` accepts interpret/aot/jit. `env.NAME` is a literal value,
subject to allowlisting. `memory-bytes`, `cpu-seconds`, `wall-ms` are positive
decimal integers. `network` accepts allow/deny and `cache` accepts
off/content-addressed. The parser borrows input until plan construction is
finished; body offset points immediately after the end marker.

## Integration and limits

- All APIs return 0 on success except boolean validators/matchers; negative
  `MULIB_SBANG_*` statuses distinguish invalid data, limits, missing/ambiguous
  selection, denial, unsupported capability and I/O.
- Define `MULIB_IMPL_SEMVER` and `MULIB_IMPL_SHA` once for linked version and
  cache APIs. Define `_POSIX_C_SOURCE=200809L` before system headers and
  `MULIB_SHEBANG_SOURCE_POSIX` / `MULIB_SHEBANG_LAUNCH_POSIX` for POSIX helpers.
- The host pins absolute interpreter paths, versions, fixed flags and optional
  script separator. Registry ties are errors. No PATH lookup is performed.
  Interpreter-header arguments require an explicit host callback, since
  flags like `-c` can change interpreter semantics. The host supplies the
  environment and exact override allowlist. Do not allow arbitrary loader
  variables (e.g. LD_PRELOAD) in a privileged context.
- A policy's backend enforcement bitmap is a trusted host assertion, not an
  enforcement implementation. The direct POSIX launcher rejects all policy
  limits, JIT/AOT and cache requests. A different trusted backend must
  implement memory/CPU/wall/network restrictions and compilation. Use
  existing sandbox/process kernels where appropriate, with their documented
  trusted-bootstrap requirements. Neither the parser nor the direct launcher
  is a sandbox.
- The cache key uses length framing, exact source and backend digest, target,
  configuration, argv and env. It does not store or validate compiled objects;
  a host content store can do so. Avoid putting secrets in shared cache inputs.
- Source reads reject observed size/timestamp changes but are not immutable
  snapshots. If an interpreter reopens a mutable path, it can read different
  bytes; a trusted loader should use a protected descriptor or staged immutable
  content. The sample uses a descriptor path on Linux, and is for trusted
  scripts only. It passes the entire file to a comment-compatible interpreter;
  other language backends can consume the body span.
- binfmt_misc can serialize magic/extension entries and P/O/F flags.
  It intentionally excludes C (credential inheritance), and uses conservative
  128-byte magic-window and 127-byte interpreter-path limits. The optional
  `MULIB_SHEBANG_BINFMT_LINUX` writer validates the passed directory filesystem
  and performs one explicit write. It never mounts or escalates. The O
  argument is opaque to the invocation parser; the example is for ordinary
  path invocation, not the O flag. Actual kernel registration requires approval
  and appropriate authorization. No host binfmt_misc registrations were made
  during development.
- Existing kernel module/API semantics differ from this userspace format;
  the alternate single-line parser deliberately requires a complete newline
  and rejects controls rather than claiming exact Linux behavior.

## Build and smoke test

From Millstone:

```sh
make build/test-shebang-custom build/mulib-shebang-custom
./build/test-shebang-custom
printf '#%%EXEC 1\n# runtime: sh\n#%%END\necho hello\n' > demo.execstone
./build/mulib-shebang-custom demo.execstone
```

The example refuses root / elevated identity and requires Linux procfs. This
direct invocation requires no registration. With an authorized, pre-mounted
binfmt_misc filesystem, an administrator could use the record builder with the
absolute path of a reviewed loader that handles the registered signature.

References: [Linux binfmt_misc](https://docs.kernel.org/admin-guide/binfmt-misc.html),
[execve](https://man7.org/linux/man-pages/man2/execve.2.html).
