# driver — the Dynamo command-line entry

This directory holds the `dynamo` script, the `dynamo-init.c` wrapper for
`dynamo init`, and the pinned JSON Schema for `Dynamo.toml`. From the
Dynamo directory, build and test the standalone host and driver with:

```sh
build_dir=$(mktemp -d)
cmake -S host -B "$build_dir"
cmake --build "$build_dir"
ctest --test-dir "$build_dir" --output-on-failure
"$build_dir/dynamo" --help
```

The standalone build uses CMake, a C11/C++17 toolchain, pkg-config and
JsonCpp development files. The driver requires Python 3.11 or newer and
its `jsonschema` package. CCAMR and valijson come from the checkout.
For the original `init`/`check` workflow, `sh driver/build.sh` still
builds `driver/dynamo-init` with `cc`, and `sh driver/tests/run.sh`
runs the Phase 2 regression tests.

## Verbs

| Verb | State | Behaviour |
| --- | --- | --- |
| `dynamo init [--scaffold-script SCRIPT] [--name NAME] [--ir-kind KIND] [--version VERSION] [--description DESC] [DIR]` | Implemented | Writes `DIR/Dynamo.toml` (default: current directory), refusing to overwrite an existing file. |
| `dynamo check [PROJECT_DIR ...]` | Implemented | Validates each project's `Dynamo.toml` and data plane; exits nonzero on any failure. |
| `dynamo build [--output-dir DIR] [PROJECT_DIR]` | Phase 3 | Normalizes a linear control plane and emits a C11 descriptor header. |
| `dynamo facet <analysis\|rewrite\|proof\|synthesis> [--name NAME] [PROJECT_DIR]` | Phase 3 | Dispatches to one kind of normalized facet descriptors. |
| `dynamo verify`, `dynamo bench`, `dynamo doc` | Planned | Reserved by the pinned v1 verb table (docs/03 §3.7). |

## `dynamo init` and the dynamo-init boundary

The Python driver does not write the project file itself. `dynamo init`
executes the compiled C11 wrapper `dynamo-init` (built by `build.sh`), which:

1. exports the initialisation context as environment variables to the
   optional scaffold script — `DYNAMO_PROJECT_DIR` (absolute),
   `DYNAMO_SCHEMA_VERSION` (`dynamo.ir/v1`), `DYNAMO_IR_NAME`,
   `DYNAMO_IR_KIND`, `DYNAMO_IR_VERSION`, `DYNAMO_IR_DESCRIPTION`;
2. spawns the scaffold script through its shebang (`execve` directly; the
   kernel interprets `#!`), with a pipe as the IPC channel;
3. reads `key = value` lines the script prints on stdout and uses them to
   override the template defaults (unrecognised keys warn on stderr; a
   nonzero scaffold exit aborts without writing);
4. writes `Dynamo.toml` atomically (temporary file + rename).

A scaffold script may create files relative to `DYNAMO_PROJECT_DIR`.
Recognised IPC keys: `name`, `version`, `description`, `ir.kind`,
`ir.profile`, `abi.header`, `abi.binding`, `control_plane.entry`,
`control_plane.serialisation` (comma-separated), `data_plane.schemas`,
`data_plane.documents`, `data_plane.homoiconic`, `facets.analysis`,
`facets.rewrite`, `facets.proof`, `facets.synthesis` (comma-separated),
`benchmark.enabled` (`true`/`false`), `benchmark.profile`.
`driver/tests/scaffold-example.sh` is a working example of the contract.

## `dynamo check`

For every project directory, in order:

1. **TOML parse.** `Dynamo.toml` is read with Python `tomllib`; a parse
   error fails the project.
2. **Schema validation.** The parsed document (TOML → JSON) is validated
   against the pinned schema `driver/schema/dynamo-ir-v1.schema.json`
   (JSON Schema 2020-12, `additionalProperties: false` everywhere).
    The driver uses Python `tomllib` and `jsonschema` for the manifest.
    The data-plane validator uses `third_party/valijson`.
3. **Referenced files.** `ir.profile`, `abi.header`, `control_plane.entry`,
   every `facets.*` entry and `data_plane.homoiconic` must exist; the
   `data_plane.schemas` glob must match at least one `*.schema.json` file,
   and `data_plane.documents` must match at least one file.
4. **Data-plane contract validator.** The validator is invoked as
   `<validator> --project <dir>` with exit code 0 = all data-plane
   documents valid, 1 = validation failures, 2 = operational error.
    Lookup order: `$DYNAMO_CONTRACT_VALIDATOR`, `dynamo-validate` next to
    the invoked driver, `tools/contract-validate`,
    `tools/validator/dynamo-validate`, and
    `tools/validator/build.sh`'s default output path. If none is executable,
    `dynamo check` prints a note and skips data-plane validation — the
    schema and referenced-file checks still run.

If `benchmark.enabled` is true a note reminds that measurement is opt-in
only (docs/07-benchmarking.md); it is not an error.

## `dynamo build` and `dynamo facet`

Both use the same manifest and referenced-file checks, require the existing
data-plane validator, and pass the project sources to `ldynamo`. The Phase 3
path requires JSON contracts and schemas under `contracts/`, which is the
validator's project scope. Other contract formats have the same limits as
in `dynamo check`. The selected control plane must be linear, and `ir.profile`
and `control_plane.entry` must resolve to the same file.

`dynamo build` writes `<name>_generated.h` and prints its path. Specify an
output directory outside the source project, or omit `--output-dir` to get
a fresh temporary directory. The generated header provides the operation
descriptors recovered from the CCAMR Lua declaration. It can be included
alongside the authored `[abi].header`.

`dynamo facet` prints a JSON array with descriptor kind, name, IR, form
and source path. `--name` selects a profile by name within the chosen kind;
when a profile omits a name its script basename without `.lua` is used.
A missing kind or name is an error. This dispatch inspects declarations
without running CCAMR Lua callbacks or Pebble adapters.

Both commands default to the current project directory. The build directory
contains the driver entry and its `dynamo-host` companion;
`DYNAMO_HOST_BINARY` can select an alternate companion.

## Files

| File | Purpose |
| --- | --- |
| `dynamo` | Driver entry (`init`, `check`, `build`, `facet`). |
| `dynamo-init.c` | C11 wrapper implementing `dynamo init` (POSIX process/pipe interfaces for the IPC boundary). |
| `build.sh` | Standalone `cc` build of the wrapper; no CMake target (AGENTS.md §8). |
| `schema/dynamo-ir-v1.schema.json` | The pinned `dynamo.ir/v1` schema. |
| `tests/run.sh`, `tests/schema-validate.py`, `tests/scaffold-example.sh` | Test suite. |

`dynamo-init` (the compiled binary) is a build artefact and is not tracked;
run `build.sh` to produce it.
