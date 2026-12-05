# Tilly SDK implementation contract (wave `tilly-expand`)

This document is normative for the eight workers. It is frozen by the
orchestrator (`Atlas`). Do not edit it; publish a contract revision through the
blotter if the ABI must change.

## Ground rules

1. **The public headers are frozen.** `include/tilly/TillyCore.h`,
   `TillyDiagnostics.h`, `TillyEnviron.h`, `TillyDirective.h`,
   `TillyFrontend.h`, `TillyIntrin.h`, `TillyLoader.h`, `TillyExecutor.h`,
   `TillyKernel.h`, `TillyFFI.h`, and `TillySDK.h` are the ABI. Implement them
   exactly. Do not rename, reorder, or delete declarations. Additive changes
   require a blotter contract revision and the orchestrator's review.
2. **Own only your files.** The file list in your task is exclusive. Never
   edit another worker's file, `src/sdk/internal.hpp`, the headers, the
   Makefile, or the CMake files.
3. **C ABI discipline.** Every `extern "C"` function must not let a C++
   exception escape. `create` functions return `NULL` on failure. Other
   functions return `tilly_status_t`; use `TILLY_INVALID_ARGUMENT`,
   `TILLY_REJECT`, `TILLY_NOT_FOUND`, `TILLY_LIMIT`, `TILLY_UNSUPPORTED`.
   Record a diagnostic through `tilly_diagnostics_error()` when one is
   available, using a stable code such as `tilly.environ.duplicate`.
4. **No new dependencies.** C++20 standard library plus the headers already in
   the tree. No JSON library, no third-party containers.
5. **Ownership.** Follow the ownership comments in the headers exactly.
   Borrowed values are never freed by the callee. Owned values are released by
   the caller with `tilly_value_destroy` / `tilly_owned_string_destroy`.
6. **Determinism.** Iteration order is insertion order. Do not use
   `unordered_map` iteration for observable output. Hash maps are fine for
   lookup only.
7. **Never leave a silent stub.** If something is unsupported, return
   `TILLY_UNSUPPORTED` and record a diagnostic.

## Shared private layout

`src/sdk/internal.hpp` defines every opaque handle. Read it before writing.
Include it as:

```cpp
#include "internal.hpp"       // from src/sdk/*.cpp
#include "tilly/TillyX.h"     // the public header you implement
```

Use `tilly_detail::view`, `tilly_detail::as_view`, and
`tilly_detail::copy` for string conversion. Do not add fields to shared
structs; use a private side table in your own translation unit if you need
extra state.

## Value helpers

- `tilly_value_clone()` must deep-copy owned strings and call `ops->clone` for
  host values. `tilly_value_destroy()` frees owned strings and calls
  `ops->destroy` for host values.
- `tilly_value_as_*` return 1 on success and 0 on mismatch, never throw.
- String values allocated by `tilly_value_string*` set
  `TILLY_VALUE_FLAG_OWNED`.

## Compile gate

Your file must compile with:

```sh
c++ -std=c++20 -Wall -Wextra -Wno-unused-parameter \
    -I include -I src/sdk -I build \
    -c src/sdk/<your-file>.cpp -o /tmp/<your-file>.o
```

`-I build` is needed only by `frontend.cpp` (generated `TillyAST.h`). If a
declaration in a frozen header is impossible to implement as written, stop and
publish a contract revision; do not edit the header.

## Tests

Each worker adds at least one standalone test in `tests/sdk/<module>.cpp` with
its own `main`, plain `assert`s, and a final `"<module> tests passed"` line. It
must compile and run with:

```sh
c++ -std=c++20 -I include -I src/sdk tests/sdk/<module>.cpp \
    src/sdk/<your-file>.cpp -o /tmp/<module>_test && /tmp/<module>_test
```

Tests are additive; the orchestrator wires them into the build.

## Blotter protocol

The shared blotter is `/dev/shm/tilly-expand`. Use `tools/blotter.py`:

```sh
python3 tools/blotter.py status --worker NAME --state working \
    --detail '{"owns":["src/sdk/x.cpp"]}'
python3 tools/blotter.py contract --worker NAME --name sdk.x --body '{"api":"..."}'
python3 tools/blotter.py note --worker NAME --kind decision --body '{"note":"..."}'
python3 tools/blotter.py review --worker NAME --id sdk.x --body '{"verdict":"accept"}'
```

Post `working` when you start, `blocked` with a precise question when you
cannot proceed, and `complete` with the files, the compile/test command output,
and any deviations when you finish. The broker (`Bastion`) reviews contracts
and the orchestrator reviews the integrated build.

## Territories

| Worker | Files | Scope |
| --- | --- | --- |
| Quartz | `src/sdk/value.cpp`, `src/sdk/diagnostics.cpp`, `tests/sdk/value.cpp`, `tests/sdk/diagnostics.cpp` | value model + diagnostics |
| Flint | `src/sdk/environ.cpp`, `tests/sdk/environ.cpp` | scopes, bindings, frames |
| Slate | `src/sdk/directive.cpp`, `tests/sdk/directive.cpp` | directive registry, argument decoding, validation |
| Ember | `src/sdk/frontend.cpp`, `tests/sdk/frontend.cpp` | AST translation, accessors, declaration |
| Onyx | `src/sdk/loader.cpp`, `tests/sdk/loader.cpp` | module catalogue, bundle scanner, aliases, Lua rendering |
| Jasper | `src/sdk/intrin.cpp`, `tests/sdk/intrin.cpp` | intrinsic registry and invocation |
| Mica | `src/sdk/kernel.cpp`, `src/kernel_bind.c`, `src/kernel_manifest.c`, `tests/sdk/kernel.cpp` | Cephyr + millstone binding |
| Bastion | `src/sdk/ffi.cpp`, `tests/sdk/ffi.cpp` | dlopen/dlsym/call; broker duties |

## Integration notes

- The executor and the rewritten engine are owned by the orchestrator. They
  call your functions exactly as declared.
- `frontend.cpp` may include `"TillyAST.h"`. The generated prefix is
  `tilly_ast`; entry point:
  `tilly_ast_program_t tilly_parse(const char *, tilly_ast_arena *, size_t *)`.
- The loader must scan the generated bundle format emitted by `src/bundle.pl`:
  `modules['<path>'] = (function()\n...\nend)()`.
- The kernel shim exports
  `const tilly_kernel_table_v1 *tilly_kernel_table_v1(void)`.
