# Tilly SDK

Tilly does not have an expression evaluator of its own. A source file is a
file declaration followed by a sequence of library calls:

```
Ns:Op(named: arguments){payload or child calls}
```

Every `Ns:Op` is a **directive**. The SDK's job is to make that surface
first-class for an embedding application: parse the calls, resolve names,
decode arguments, provide scopes, dispatch or validate the call, and collect
output and diagnostics.

The headers in this directory are the C ABI. They contain no C++ types, so the
same interface is usable from C, C++, Rust, or a scripting FFI.

## Layers

| Header | Role |
| --- | --- |
| `TillyCore.h` | status codes, spans, strings, the dynamic value model |
| `TillyDiagnostics.h` | severity, records, sinks, rendering |
| `TillyFrontend.h` | source to an immutable form forest |
| `TillyLoader.h` | bundled library catalogue, preludes, import aliases |
| `TillyDirective.h` | the callable surface, argument specs, decoding |
| `TillyEnviron.h` | insertion-ordered scopes and procedure frames |
| `TillyIntrin.h` | native callables behind directives |
| `TillyFFI.h` | explicit shared-library access (integers/pointers only) |
| `TillyKernel.h` | millstone kernels bound through Cephyr |
| `TillyExecutor.h` | the run loop, budgets, output |
| `TillySDK.h` | the aggregate lifecycle |

The executor composes the layers:

```
source -> frontend -> forms
                     |
                     v
            loader aliases + directive registry
                     |
                     v
       engine (library calls) -> environ / intrinsics
                     |
                     v
            diagnostics + output + exit status
```

## Ownership

- `tilly_value_t` returned by value is owned by the caller. Release with
  `tilly_value_destroy`. Strings created by `tilly_value_string*` are owned and
  deep-copied.
- Functions returning `tilly_string_t` return a **borrowed** slice valid until
  the owning form, module, or executor is destroyed.
- `tilly_owned_string_t` is always owned; release with
  `tilly_owned_string_destroy`.
- A directive descriptor is copied at registration. Its `invoke` pointer and
  `user` pointer are borrowed.
- No C++ exception crosses the C ABI. Failures are status codes plus a
  diagnostic when one is available.

## Minimal embedding

```c
#include <tilly/TillySDK.h>

int main(void)
{
    tilly_sdk_config_t config = {
        .struct_size = sizeof(config),
        /* The CLI validates the YAML manifest before this call; an embedder
         * that accepts raw source supplies the validated JSON directly. */
        .manifest_json = "{\"name\":\"Embed\"}",
    };
    tilly_sdk_t *sdk = tilly_sdk_create(&config);
    if (!sdk)
        return 1;

    const char *source =
        "G:Declare(Program, type: CLI, specs: YAML)\n"
        "{$schema: \"CLISpecs.schema.json@v1\"\n"
        " name: \"Embed\"\n};\n"
        "G:Import(Core){std.system.core};\n"
        "Core:SystemCall{getpid};\n";
    tilly_run_options_t options = {
        .struct_size = sizeof(options),
        .mode = TILLY_MODE_RUN,
    };
    tilly_status_t status = tilly_sdk_run_source(
        sdk, (tilly_string_t){ source, strlen(source) }, "inline.tly", &options);

    if (status != TILLY_OK) {
        tilly_owned_string_t text = {0};
        tilly_sdk_render_diagnostics(sdk, &text);
        fwrite(text.data, 1, text.size, stderr);
        tilly_owned_string_destroy(&text);
    }
    tilly_sdk_destroy(sdk);
    return status == TILLY_OK ? 0 : 1;
}
```

A sink passed in `config.output` receives every output chunk synchronously; that
is how the `tilly` CLI preserves the ordering between library output and child
process output.

## Registering a directive

A directive is a name, a namespace, an option table, and a handler:

```c
static tilly_status_t define_proc(tilly_executor_t *executor, tilly_call_t *call,
                                  tilly_value_t *out)
{
    const tilly_value_t *name = tilly_call_value(call, "name");
    if (!name) return TILLY_REJECT;
    /* ... install the procedure in your library ... */
    *out = tilly_value_nil();
    return TILLY_OK;
}

static const tilly_option_spec_t options[] = {
    { TILLY_STRING("name"), TILLY_ARG_STRING, 1 },
    { TILLY_STRING("inherit"), TILLY_ARG_BOOLEAN, 0 },
};

const tilly_directive_desc_t desc = {
    .struct_size = sizeof(desc),
    .name = TILLY_STRING("Define"),
    .name_space = TILLY_STRING("Proc"),
    .flags = TILLY_DIRECTIVE_BODY,
    .options = options,
    .option_count = 1,
    .invoke = define_proc,
};
tilly_directive_register(sdk->directives, &desc);
```

`tilly_executor_dispatch` validates a call against its descriptor and enforces
the output/value budgets. The rewritten Tilly engine registers the library's
`forms` tables this way; the SDK is the single authority on which `Ns:Op` names
are legal.

## millstone kernels through Cephyr

`TillyKernel.h` binds the `millstone/kernels` amalgamation without linking it
into the executable:

1. `src/kernel_bind.c` includes the selected `MULIB_IMPL_*` kernels and exports
   `const tilly_kernel_table_v1 *tilly_kernel_table_v1(void)`.
2. The host compiler produces the loadable shim (`build/tilly-kernels.so`).
3. Cephyr emits the declaration interface of `src/kernel_manifest.c` with
   `--emit-interface=sexp`. Cephyr resolves every kernel prototype, target and
   data model; its host x86-64 backend deliberately rejects the by-value
   aggregate ABI used by some millstone headers, so the interface is the
   authoritative catalogue rather than an object file.
4. At runtime `tilly_kernel_bind_catalogue_file()` opens the shim and binds each
   catalogue entry, registering it as a `TILLY_INTRIN_KERNEL` intrinsic.
   `tilly_kernel_bind_cephyr()` performs steps 3 and 4 on demand.

The CLI binds `tilly-kernels.so` automatically when it sits next to the
executable, and the runtime prefers those bound addresses for PEG and markup
operations (falling back to the statically linked amalgamation when no shim is
present). Set `TILLY_KERNEL_TRACE=1` to see each bound kernel call. Expose the
result with:

```sh
build/tilly kernels --library build/tilly-kernels.so \
    --catalogue build/tilly-kernels.sexp
```

`TILLY_KERNELS` and `TILLY_KERNELS_CATALOGUE` override the paths.

The shim also carries a generated inventory of **every** millstone kernel
header known to Tilly, bound or not, exported as
`tilly_kernel_inventory_v1()`. `tilly kernels --inventory` prints it. The
inventory is maintained by `scripts/sync_kernels.pl`, which scans
`millstone/kernels` and regenerates `kernels/registry.json` and
`src/kernel_inventory.h`; CI runs it so a newly added upstream kernel cannot
be silently ignored.

## Domainlets

A domainlet is a small form library imported as `domainlets.<name>`. The build
generates them from `domainlet-src/*.domain` into `domainlets/<name>.lua`
(`scripts/gen_domainlets.pl`); the generated files are embedded in the library
bundle, so `G:Import(){domainlets.geometry}` works out of the box and binds the
alias `geometry`.

External domainlets are loaded on demand. `TillyLoader.h` adds:

```c
const tilly_string_t paths = TILLY_STRING("/opt/tilly/domainlets");
const tilly_string_t local = TILLY_STRING("./domainlets");
const tilly_string_t module = TILLY_STRING("domainlets.geometry");
tilly_loader_set_domainlet_path(loader, paths);
tilly_loader_add_domainlet_directory(loader, local);
tilly_loader_load_domainlet(loader, module);
```

`tilly_loader_set_domainlet_path` accepts a comma-separated directory list,
matching `$TILLY_DOMAINLET_PATH`; the SDK reads that variable when
`tilly_sdk_config_t.domainlet_path` is NULL. `tilly_loader_load_domainlet`
searches each directory for `<name>.lua`, adds it to the catalogue, and records
`tilly.loader.domainlet` when nothing matches. The executor preloads every
top-level `G:Import(){domainlets.*}` before rendering the engine's module
table, so external domainlets are available exactly like bundled ones.

## Rewritten engine

`src/engine.lua` is the engine. It owns no language semantics:

- it reads the form forest through `tilly_form_*`;
- imports modules through `tilly_import` and validates names through
  `tilly_directive_present`;
- decodes named arguments through the imported symbol packs;
- hands resolved forms to the library handlers (`lower`, `plan`, `declare`,
  `website`);
- emits output through the executor and reports failures as diagnostics.

The library modules under `std/` and `symbols/` are unchanged and remain the
authority for form semantics. The previous monolithic `pass.lua` driver was
removed.

## Development wave

The SDK was implemented by eight workers coordinated through a shared blotter
at `/dev/shm/tilly-expand` (manifest, per-worker status, contracts, verdicts,
append-only journal). The contract is `src/sdk/CONTRACT.md` and the tooling is
`tools/blotter.py`.
