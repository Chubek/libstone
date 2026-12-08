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
