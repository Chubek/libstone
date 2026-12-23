# DOMBuild vendored dependencies

Self-contained snapshots of every third-party source DOMBuild needs to
bootstrap itself without network access. The dogfood helpers
(`dogfood/build_dombuild.py`) and the standalone CMake project
(`dombuild/CMakeLists.txt`) prefer these copies; `install.sh --dogfood off`
falls back to the monorepo `third_party/` trees instead.

| Directory | Upstream | Commit | Used as |
| --- | --- | --- | --- |
| `lua/` | https://github.com/lua/lua.git | `0b29f408433e92953cc72b1d3e06c7ac8139e439` | compiled into `lualib` |
| `globpp/` | https://github.com/p-ranav/glob.git | `9500d81a9798318252c0695ce909d56b35171173` | compiled into `globpp` (`include/`, `source/glob.cpp`) |
| `dynalo/` | https://github.com/maddouri/dynalo.git | `411199d712003195966b380bb4f5dcd2d63f4733` | `add_subdirectory` (header-only loader) |
| `kaguya/` | https://github.com/satoren/kaguya.git | `cf0451a36132bb8985d593e683ba85f616d7b027` | header-only Lua/C++ binding (`include/`) |
| `CLI11/` | https://github.com/CLIUtils/CLI11.git | `569d9ae5813cb7d26a3da179288a84b8089b54d1` | header-only CLI parsing (`include/`; umbrella header `CLI/CLI.hpp`) |
| `libgit2/` | https://github.com/libgit2/libgit2.git | `919f6d56705c158dfa96cf070799ce91c07834f9` | static Git acquisition, recursive submodules and remote probing |

Snapshots are depth-1 exports with Git metadata removed and pruned to the
files the build consumes (see `VENDORED.lock.json`). Refresh them with:

```sh
sh dombuild/vendored/sync.sh
```

`sync.sh` re-exports each upstream at the commit pinned in
`VENDORED.lock.json` (pass `--latest` to move to the current upstream
`HEAD`, then record the new commits back into the lock file).
