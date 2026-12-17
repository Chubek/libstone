# ArchBox

ArchBox launches a program in a Linux sandbox. It forwards arguments directly
and returns the program's exit status (or `128 + signal`). Setup failures
return 125; a missing or non-executable command returns 127 or 126, respectively.

```sh
cmake -S cornerstone/ArchBox -B build-archbox
cmake --build build-archbox
build-archbox/archbox --version
```

The build requires a C++20 compiler, Flex, pkg-config, zlib, and libsystemd
development headers. The CLI tests also use Python 3. It uses the repository's
libconfuse, Sandstone ObjChain, and Millstone kernels. The optional
[eBPF backend](bpf/README.md) additionally
uses libbpf and a BPF-capable Clang or a prebuilt policy object.
To build from the Libstone root, enable `LIBSTONE_BUILD_ARCHBOX`.

## Launch and configure

From your project directory:

```sh
archbox init --local
archbox python -c 'print("hello")'
```

`init --local` creates `.archbox/ArchBox.conf`, `script.lua`, `plugins/`, and
`extensions/example.lua`. It preserves existing files. Use `archbox -- PROGRAM`
when the program name is also an ArchBox command or option.

Settings are applied in ascending precedence:

1. Built-in defaults.
2. `$ARCHBOX_HOME/ArchBox.conf`. `ARCHBOX_HOME` defaults to
   `$XDG_CONFIG_HOME/archbox`, or `$HOME/.config/archbox` when `XDG_CONFIG_HOME`
   is unset.
3. The nearest `ArchBox.conf` in the launch directory or one of its ancestors.
4. `ArchBox.conf` in the nearest ancestor `.archbox/` directory.
5. The configured Lua script, listed Lua extensions, and listed native plugins,
   in that order.

Only options explicitly set in a file replace lower-priority values. Lists
replace earlier lists; `{}` clears one. Relative `script`, `virtual_env`, and
`cgroup_parent` paths are relative to the declaring config file. See
[`ArchBox.conf`](ArchBox.conf) for the full set of options.

The namespace backend creates a private mount tree, process namespace, IPC
namespace and hostname namespace. It exposes the project workspace and system
paths needed to run programs, plus explicitly selected paths such as a virtual
environment. Unselected home and runtime trees are not mounted; the command
still receives its standard streams and environment. The command starts with
no ambient privileges. Use ArchBox in a directory you intend the program to
access: the workspace is writable outside the system tree. Namespace setup
requires Linux support for user namespaces, the modern mount API, pidfds,
and seccomp; an unavailable required feature causes the launch to fail.

Networking defaults to `none`. `host` explicitly shares host networking.
`filter` requires `backend = "ebpf"` and applies the configured IPv4/IPv6
`whitelist` and `blacklist`. A `proxy` sets standard proxy environment
variables for applications that honor them. `virtual_env` sets `VIRTUAL_ENV`
and prepends its `bin/` to the command's `PATH`.

## Add-ons

List add-ons by filename in `ArchBox.conf`. Each file is looked up first in
`.archbox/` and then in `$ARCHBOX_HOME/`, under the appropriate subdirectory:

```conf
script = "script.lua"
extensions = { "example.lua" }       # extensions/
plugins = { "configure.so" }         # plugins/
# bpf_plugins = { "devices.bpf.o" }  # plugins/ with backend = "ebpf"
```

Lua config scripts and extensions share the `larchbox` API in Mune. For example:

```lua
local box = require("larchbox")
box.set_env("APP_MODE", "development")
box.set_virtual_env(".venv")  -- relative to the project root
```

Other setters are `set_backend`, `set_network`, `set_proxy`, `set_whitelist`,
`set_blacklist`, and `set_dbus`. Each script gets a fresh bounded Lua state;
changes to settings are carried forward to the next script.

Native plugins are ELF shared libraries that export `archbox_plugin_configure_v1`
from [`archbox/plugin.h`](include/archbox/plugin.h) themselves. ArchBox checks
the export with ObjChain and loads the library with `dlopen`. Plugins run with
the launcher's privileges. Project profiles and
add-ons are trusted inputs; review them before launching from an unfamiliar
project. Embedders can reject configurations that request any add-ons with
`ARCHBOX_DISABLE_ADDONS`.

## Embedding

The installed library provides the C ABI in `<archbox/archbox.h>` and a
C++20 wrapper in `<archbox/archbox.hpp>`. CMake consumers can use
`find_package(ArchBox CONFIG REQUIRED)` and link to `ArchBox::archbox` or
`ArchBox::cpp`, respectively. The same launch code is used by the CLI and
both APIs.

```c
#include <archbox/archbox.h>

const char *const command[] = {"/bin/echo", "hello", NULL};
archbox_exit_status status;
char diagnostic[512];
archbox_error error = archbox_run(NULL, command, &status, diagnostic, sizeof diagnostic);
/* On ARCHBOX_OK, examine status.exit_code and status.signal_number. */
```

```cpp
#include <archbox/archbox.hpp>

const std::string command[] = {"/bin/echo", "hello"};
const auto status = archbox::run(command);
```

## D-Bus

Set `dbus = true` to publish a read-only launch object on the session bus.
`dbus_address` can override the address with a Unix-socket bus address.
Discover each live launcher under `org.archbox.Instance.p<PID>_<ID>`; the
object path is `/org/archbox/Instance/p<PID>_<ID>`. The
`org.archbox.Instance1` interface provides `GetStatus() → suii` (state,
host-visible sandbox PID, exit code, signal number), `Started(u)`, and
`Finished(uii)`. The launcher drops the bus name after exit.
