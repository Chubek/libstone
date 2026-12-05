# CLI — `python -m am8sdk`

The SDK ships a single command-line entry point. No installation is required; put
the SDK directory on `PYTHONPATH` (or `cd` into it) and run:

```sh
export PYTHONPATH="$PWD/cornerstone/Amalgam8/SDK"
python3 -m am8sdk --version

# equivalently:
cd cornerstone/Amalgam8/SDK
python3 -m am8sdk --version
```

Global options must appear **before** the subcommand:

| Option | Meaning |
| --- | --- |
| `--version` | Print `am8sdk 1.0.0` and exit. |
| `--targets DIR` | Use `DIR` instead of the default targets directory. |
| `-h`, `--help` | Show help (top-level or per-subcommand). |

The default targets directory is `../targets` relative to the package. Override
it with the `AM8_TARGETS` environment variable — it is read by
`default_targets_dir()`. `--targets DIR` takes precedence for a given invocation.

```sh
export AM8_TARGETS=/path/to/targets
python3 -m am8sdk --targets /path/to/targets targets
```

## Subcommands

| Subcommand | Purpose |
| --- | --- |
| `targets` | List target descriptions. |
| `paradigms` | List paradigm interfaces. |
| `validate` | Validate all `.t`/`.ti` files and cross-references. |
| `adapt` | Render AMIR (or `.am8`) into a target language. |

### `targets`

Lists each `*.t` file as tab-separated `id`, `display`, `paradigm`, `extension`.
A target that fails to load is shown as `ERROR: ...` on its line (the command
still succeeds).

```sh
python3 -m am8sdk targets
```

### `paradigms`

Lists each `ti/*.ti` as tab-separated `id`, `display`, `evaluation`.

```sh
python3 -m am8sdk paradigms
```

### `validate [--schema PATH]`

Runs `validate_all` over every `.t` and `.ti`, checks that paradigm/hint
references resolve to real `.ti` files, prints a summary, and exits non-zero on
any problem. The default schema path is
`<targets-dir>/target.schema.json@v1` (`default_schema_path`).

```sh
python3 -m am8sdk validate
python3 -m am8sdk validate --schema ../targets/target.schema.json@v1
```

Successful output ends with `OK: N targets, M paradigms validated.`; failures
print each `  problem: ...` and a final `FAILED: N problem(s)` to stderr.

### `adapt --target ID [--from-am8] INPUT [-o OUT]`

Renders source. With `--from-am8`, `INPUT` is `.am8` source parsed by
`parse_am8`; otherwise `INPUT` is an AMIR JSON file (parsed by `json.loads`). The
result is written to stdout, or to `OUT` when `-o`/`--output` is given (a short
`wrote ...` note goes to stderr). `--target`/`-t` is required and must match a
`*.t` id (case-sensitive file stem).

```sh
cd cornerstone/Amalgam8/SDK

# AMIR JSON -> stdout
python3 -m am8sdk adapt --target C examples/minimal.amir.json

# .am8 subset -> C header file
python3 -m am8sdk adapt --target C --from-am8 examples/minimal.am8 -o /tmp/minimal.h

# another target, to stdout
python3 -m am8sdk adapt --target Python examples/minimal.amir.json

# custom targets directory
python3 -m am8sdk --targets /path/to/targets adapt -t C examples/minimal.amir.json
```

The `C` target is the verified reference; other targets are supplied as
independent `targets/*.t` data files.

## Exit codes

| Code | Meaning |
| --- | --- |
| `0` | Success — including `--help`, `--version`, and `targets`/`paradigms` (a single un-loadable item is reported inline as `ERROR:` but does not fail the command). |
| `1` | Runtime or validation errors: invalid AMIR (`AmirError`), `.am8` parse error (`ParseError`), target/paradigm load error (`TargetError`), missing/unreadable input (`OSError`), malformed JSON, or `validate` problems. `main()` prints `am8sdk: <message>` to stderr. |
| `2` | argparse usage errors (unknown option, missing subcommand, missing required `--target`/`INPUT`), with the standard argparse message on stderr. |

Diagnostics from the SDK go to stderr; rendered source goes to stdout (unless
`-o` is used). `validate` prints its human-readable summary to stdout and problem
details to stderr.

## Environment variables

- `AM8_TARGETS` — overrides the targets directory (used by `default_targets_dir()`).
- `PYTHONPATH` — makes the `am8sdk` package importable without `cd`-ing into `SDK/` (e.g. `cornerstone/Amalgam8/SDK`).
