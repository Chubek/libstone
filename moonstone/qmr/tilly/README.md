# QMR in Tilly and Millstone Mune

This is a QMR command-line implementation, not a wrapper around the original
C++ renderer. Tilly owns the compile procedure, from reading a source bundle
to returning a Lua render program and a source map. Millstone's Mune evaluates
that program in a fresh, limited state. Run templates you trust; this is not
a sandbox.

## Build and run

From the repository root, with a POSIX/Linux build environment and Python 3:

```sh
make -C commissary/tilly
make -C moonstone/qmr/tilly

export QMR_TILLY="$PWD/commissary/tilly/build/tilly"
moonstone/qmr/tilly/qmr moonstone/qmr/examples/greeting.qmr --define name=QMR
moonstone/qmr/tilly/qmr moonstone/qmr/examples/layout.qmr \
    --data moonstone/qmr/examples/data.json
make -C moonstone/qmr/tilly check TILLY="$QMR_TILLY"
```

The runner links the actual in-tree `millstone/kernels/mulib-mune.h` and uses
the Mune interpreter, not Lua/Kaguya, the Mune JIT, or Cephyr-generated kernel
adapters. `--tilly` and `--mune-runner` (or `QMR_TILLY` and `QMR_MUNE_RUNNER`)
select local executables. Use a Tilly build that supports Marble form modules.
To compare representative output byte-for-byte with the legacy renderer, pass
`NATIVE_QMR=/absolute/path/to/legacy-qmr` to `make check`.

## What runs where

| Component | Responsibility |
| --- | --- |
| `core/Compile.tly` | Marble entry point; uses Tilly `Proc`, `std.io.file`, `std.text.string`, and the boolean and integer symbol packs. |
| `core/forms.lua` | Within Tilly, a CCAMR form provider implements byte-oriented template scanning and code generation. It is not a second CLI or renderer. The current Tilly declarative stdlib does not expose the primitives for this scanner as ordinary forms. |
| `runtime/mune_runner.c` | Small native binding for a bounded Mune VM; supplies the restricted Lua helper surface and writes the returned rendered bytes. It does not recognize QMR tags. |
| `qmr` | A Python CLI transport: stages templates, validates JSON, passes data as quoted literals, invokes Tilly and Mune without a shell, and maps diagnostics. It does not scan or render templates. |

Marble pins the Tilly entry point and form provider. After editing either, run
`tilly marble install` in `core/` and review the lock diff. For packaging, keep
`qmr`, `core/`, and the runner together or explicitly supply the runner path.

## Compatibility and bounds

- Supports escaped and raw tags, Lua statements, trim markers, comments,
  includes with explicit `vars`, and the HTML, XML, JSON and plain codecs.
  Codecs escape interpolation, not the surrounding document. Raw blocks and
  `qmr.safe_html` still require an explicit trust decision.
- For a template selected under `--root` (default: its containing directory),
  the launcher stages regular, non-hidden `.qmr` files from that tree and the
  main template. Includes can only select a staged file. Hidden directories,
  symlinks, absolute include paths and parent traversal are excluded; recursive
  includes are detected. Use a dedicated template directory: every staged
  template is compiled, even if not selected by the render.
- CLI budgets include 128 sources, 256 KiB per template, 1 MiB per bundle or
  generated Lua including context, 128 KiB per JSON document, and 1 MiB of
  rendered output. The CLI also bounds both subprocesses' elapsed time and
  captured data. Mune separately limits VM memory and execution work. These
  limits protect the normal workflow; they are not isolation for hostile code.
- JSON integer inputs must fit signed 64 bits. Lua treats a JSON null as nil,
  so nulls in arrays are holes and cannot be iterated as ordinary values with
  `ipairs`. `--define KEY=VALUE` sets strings and overrides the JSON object.
- Hosted Lua is deliberately narrower than the old runtime. Programs relying
  on arbitrary Lua standard library facilities must use the legacy backend
  until their needed operations are ported. `--check` still runs the template.
- The C++ and C embedding APIs and their CMake executable remain intact. This
  port does not replace those ABIs, compiled-program caching, or all behaviors
  of the embedding API. Use the Tilly command explicitly during migration.

`tests/integration.py` exercises both actual processes and checks representative
comparisons, Unicode and nested context, source diagnostics, unsafe include
paths, cycles, and exhausted budgets. `runtime/test_runner.sh` exercises the
standalone Mune bridge.
