# Marble: Tilly projects and packages

Marble is built into the `tilly` CLI. Run its commands from the project root:

```sh
mkdir demo && cd demo
tilly marble init demo
tilly marble check
tilly marble install
tilly marble run
```

The starter prints `42`. `init` creates `Marble.toml` and, if absent, a
`Main.tly`; it never overwrites an existing manifest or source file.

## Manifests

Use exactly one of `Marble.toml`, `Marble.yaml`, `Marble.yml`, or `Marble.json`
in each project or dependency directory. All are validated against the same
embedded [Marble.schema.json@v1](schemas/Marble.schema.json@v1). Quote version
strings in YAML and quote the `"$schema"` key and dotted module keys in TOML.

A project depending on a local package, in TOML:

```toml
"$schema" = "Marble.schema.json@v1"
name = "shop"
version = "0.1.0"
entrypoint = "Main.tly"

[dependencies.money]
path = "../money"
version = "1.2.0"
```

The same project in YAML:

```yaml
$schema: Marble.schema.json@v1
name: shop
version: "0.1.0"
entrypoint: Main.tly
dependencies:
  money:
    path: ../money
    version: "1.2.0"
```

And in JSON:

```json
{
  "$schema": "Marble.schema.json@v1",
  "name": "shop",
  "version": "0.1.0",
  "entrypoint": "Main.tly",
  "dependencies": {
    "money": { "path": "../money", "version": "1.2.0" }
  }
}
```

A library-only package omits `entrypoint`. For example, `../money/Marble.toml`
might declare:

```toml
"$schema" = "Marble.schema.json@v1"
name = "money"
version = "1.2.0"

[modules]
"money.format" = "src/format.lua"
```

`src/format.lua` is a CCAMR/Lua Tilly form module returning a table with
`forms` and `lower`, like the modules in `std/`. After installation the
project can load it with `G:Import(Money){money.format};`. Module names are
globally unique across the graph; `std.*` and `symbols.*` are reserved.
An entrypoint or module file must resolve inside the package declaring it.
A dependency path may refer to a sibling directory.

## What the commands do

- `check` validates manifests, version pins, the transitive graph, and declared
  source paths. It does not write a lockfile or execute package code.
- `install` resolves local packages **in place** and atomically writes
  `Marble.lock`. No downloads, archive extraction, shell hooks, or global
  installation. Commit the lockfile with the project.
- `install --locked` checks the current graph against the lockfile without
  modifying it. Exact `MAJOR.MINOR.PATCH` versions are required. Cycles,
  duplicate module names, mismatched pins, and two paths for one package ID are
  errors.
- `run [PROCEDURE [ARG...]]` checks the lock, then runs the project's entrypoint
  through Tilly using the verified source bytes and registered form modules.
  Changed manifests, entrypoints, or module sources require a reviewed
  `install` to refresh the lock. Equivalent TOML, YAML, and JSON manifests
  produce the same normalized manifest digest.

Marble v1 covers local path dependencies, not registry publishing, Git
resolution, version ranges, or native builds. The lock records project-relative
package paths and SHA-256 hashes of normalized manifests and declared source
files. It does not sign packages or pin unrelated files and runtime resources.
Running a project evaluates its CCAMR modules; use only trusted local packages.
Marble does not change the opt-in or search rules for Tilly's native C kernels.

`make test-marble` runs the focused integration test. CMake builds register it
as `tilly_marble` in CTest.

## Project-local virtual environments

A Marble virtual environment pins the project's **declared Tilly entrypoint and
form modules** in a private directory. It keeps a copy of the exact source bytes
verified against your lockfile, including transitive local dependencies.

```sh
tilly marble install                          # review/create Marble.lock
tilly marble venv                             # create .venv (or supply a directory)
tilly marble install --venv .venv              # snapshot the locked sources
tilly marble run --venv .venv                   # run the snapshot
tilly marble install --locked --venv .venv      # verify snapshot matches live lock
```

As a shortcut in a POSIX-compatible shell, run `. .venv/bin/activate` from the
project root. This sets `MARBLE_VENV` for `marble install` and `marble run` without
modifying `PATH`. Use `deactivate` to leave it, or pass `--venv DIR` to pick
another environment explicitly. In Fish, use the explicit flag. No activation
is needed for CI. Plain `tilly run PROGRAM` is unchanged.

Run these commands from the owning project root. Each environment is independent:
updating one does not update another. Edits to your checkout do not affect a venv
run, even if the original dependency directories are no longer available. To
update, deactivate if needed, review the edit, run regular `marble install` to
refresh the root lock and then `marble install --venv DIR` to replace that
environment's snapshot. If verification fails, the previous snapshot is retained.
Ignore the environment directory in Git and recreate it rather than relocating
it to another checkout. The installed Tilly executable and bundled standard
library are not copied.

**This is package isolation, not a sandbox.** A venv does not pin arbitrary
runtime files, environment variables, native kernels, or network access. The
lock verifies source consistency; it does not authenticate a venv created by
someone else. Run only trusted snapshots.
