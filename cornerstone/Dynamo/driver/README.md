# driver — the Dynamo command-line entry

This directory holds the Phase 2 driver core: the `dynamo` script, the
`dynamo-init.c` wrapper for `dynamo init`, and the pinned JSON Schema for
`Dynamo.toml`. Build and test with:

```sh
sh driver/build.sh        # builds driver/dynamo-init with cc
sh driver/tests/run.sh    # full test suite (scratch space under
                          # /mnt/warble/tempdir/opencode, never /tmp)
```

## Verbs

| Verb | State | Behaviour |
| --- | --- | --- |
| `dynamo init [--scaffold-script SCRIPT] [--name NAME] [--ir-kind KIND] [--version VERSION] [--description DESC] [DIR]` | Implemented | Writes `DIR/Dynamo.toml` (default: current directory), refusing to overwrite an existing file. |
| `dynamo check [PROJECT_DIR ...]` | Implemented | Validates each project's `Dynamo.toml` and data plane; exits nonzero on any failure. |
| `dynamo build`, `dynamo facet …`, `dynamo verify`, `dynamo bench`, `dynamo doc` | Planned | Reserved by the pinned v1 verb table (docs/03 §3.7); the driver reports them as not implemented. |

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
   **Documented limitation:** the bridge uses Python `tomllib` +
   `jsonschema` rather than the planned `third_party/tomlc99` +
   `third_party/valijson` pairing. The schema document itself is the pinned
   contract either way; the library pairing remains a Phase 3 item.
3. **Referenced files.** `ir.profile`, `abi.header`, `control_plane.entry`,
   every `facets.*` entry and `data_plane.homoiconic` must exist; the
   `data_plane.schemas` glob must match at least one `*.schema.json` file,
   and `data_plane.documents` must match at least one file.
4. **Data-plane contract validator.** The validator is invoked as
   `<validator> --project <dir>` with exit code 0 = all data-plane
   documents valid, 1 = validation failures, 2 = operational error.
   Lookup order: `$DYNAMO_CONTRACT_VALIDATOR`, `tools/contract-validate`,
   `tools/validator/dynamo-validate`, and `tools/validator/build.sh`'s
   default output path. If none is present or executable, `dynamo check`
   prints a note and skips data-plane validation — the schema and
   referenced-file checks still run.

If `benchmark.enabled` is true a note reminds that measurement is opt-in
only (docs/07-benchmarking.md); it is not an error.

## Files

| File | Purpose |
| --- | --- |
| `dynamo` | Driver entry (`init`, `check`; other verbs reserved). |
| `dynamo-init.c` | C11 wrapper implementing `dynamo init` (POSIX process/pipe interfaces for the IPC boundary). |
| `build.sh` | Standalone `cc` build of the wrapper; no CMake target (AGENTS.md §8). |
| `schema/dynamo-ir-v1.schema.json` | The pinned `dynamo.ir/v1` schema. |
| `tests/run.sh`, `tests/schema-validate.py`, `tests/scaffold-example.sh` | Test suite. |

`dynamo-init` (the compiled binary) is a build artefact and is not tracked;
run `build.sh` to produce it.
