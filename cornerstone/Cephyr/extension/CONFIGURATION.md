# Configuring extensions and plugins

The driver reads these optional settings from its selected `Cephyr.toml`
(`--config FILE` takes precedence over `CEPHYR_CONFIG`, then `./Cephyr.toml`):

```toml
[extensions]
search_dirs = ["scripts", "/opt/project/extensions"]
load = ["BuildChecks", "./scripts/constants.ccamr"]
write_roots = ["out"]
native = ["plugins/libproject.so"]
```

`load` and the repeatable `--extension` / `-CX` take canonical names or
direct paths. A direct path can be absolute or contain `/` (use `./` for a
local file). A bare `.ccamr` or `.lua` filename can also be used as a path
if no canonical name matches. Both forms require the
[`{!CephyrExtension:(v1, "Name")}` header](README.md) at the start of the file.
Paths in TOML are relative to the selected configuration file; CLI paths
are relative to the working directory.

Name lookup scans each configured directory nonrecursively without executing
its files. The first directory with a matching header wins; duplicate matches
within that directory are an error. If `search_dirs` is omitted, Cephyr uses
`CEPHYR_EXTENSION_PATH`, a colon-separated list relative to the working
directory. Empty components are ignored. There is no built-in search directory.
Up to eight scripts of 1 MiB each can be selected across TOML and CLI; each
canonical name may be loaded once per compilation.

Each script has CCAMR's default host capabilities unless granted here:

- `read_roots` and `write_roots` grant file access through CCAMR, including
  `meta.serialize` file and mmap sinks. Paths in these arrays resolve
  relative to the configuration file.
- `allow_env`, `allow_clock`, and `allow_modules` are booleans, defaulting to
  `false`. They enable CCAMR environment access, the host clock, and module
  loading respectively. File-based modules also need read roots.
- `--allow-extension-ppx` grants external PPX execution. The PPX runs with the
  compiler process's privileges and inherits its environment.

Treat extension scripts and PPX programs as trusted build inputs. CCAMR
capabilities govern library operations; they are not a sandbox.

For each hook stage, the order is **request SDK, configured native plugins,
configured CCAMR extensions, CLI CCAMR extensions**. Array order is preserved
within a list and within a plugin's descriptor.
All registrations form one SDK pipeline, subject to its existing limits
and conflict checks. Duplicate hook names, duplicate directive name/target
pairs, or competing assembly hooks for the same target are errors, not
overrides. When resolving a directive, an exact target match still wins
over an untargeted match.

## Trusted native SDK plugins

Native plugins are host shared objects with the same privileges as the
compiler. **Use `--allow-native-plugins` only with a trusted configuration
and trusted plugins and dependencies.** The flag must be in the driver's
arguments (including explicit embedding argv); neither `Cephyr.toml` nor an
environment variable grants permission. A nonempty `native` list without
this flag fails compilation before opening any configured native plugin.

Build the plugin for the host running Cephyr, not the compilation target.
Include `<cephyr/CephyrPlugin.h>` and export `cephyr_plugin_v1` with C
linkage. For example, a plugin with no registrations:

```c
#include <cephyr/CephyrPlugin.h>

const cephyr_sdk *cephyr_plugin_v1(void)
{
    static const cephyr_sdk sdk = {
        sizeof(cephyr_sdk), CEPHYR_SDK_ABI_VERSION, NULL, 0, NULL, 0
    };
    return &sdk;
}
```

```sh
cc -shared -fPIC -I<prefix>/include -o plugins/libproject.so project.c
cephyr --config Cephyr.toml --allow-native-plugins -c example.c
```

The versioned entry point returns a non-null, borrowed `cephyr_sdk`
descriptor. Set `struct_size` and `abi_version` as shown and populate the
usual [SDK registration arrays](../SDK.md). The descriptor, its arrays and
strings, and callback state must remain valid throughout the compile. Do
not free or modify the registration data during the call. Entry and
callbacks must not throw across the C ABI, and plugins with mutable
shared state must handle concurrent compile calls.

The driver accepts up to eight native plugin paths. It uses `RTLD_NOW |
RTLD_LOCAL` and holds each successful load open through compilation.
`RTLD_LOCAL` limits symbol visibility; it is not a sandbox. The normal SDK
limits (64 hooks and 64 directives total, including request and CCAMR
registrations) apply to the combined pipeline.
Native plugin paths are explicit and cannot contain `$`.
