# Cephyr environments

Cephyr has one explicit translation-environment setting instead of separate
ad-hoc driver flags. An environment selects:

- the predefined `__STDC_HOSTED__` value (`1` hosted, `0` freestanding);
- whether the hosted-`main` rules apply to C definitions;
- the default standard-library policy (`cephyr`, `system`, or `none`);
- whether the packaged startup object and library are injected at link time;
- which default headers are visible.

The built-in default is **hosted**: `__STDC_HOSTED__` is `1`,
`stdlib = "cephyr"`, the packaged startup/library are used for a link, and the
bundled hosted include tree is visible.

## Precedence

Each source contributes only the fields it names. A named field overrides the
same field from every lower-precedence source, so a triple-specific
`Cephyr.toml` entry can override the mode without discarding another layer's
header or library choice.

| Rank | Source | Example |
| --- | --- | --- |
| A (highest) | `Cephyr.toml` entry for the **resolved** triple | `[triples."riscv64-unknown-elf"]` |
| B | explicit command line | `--environment=freestanding`, `-ffreestanding`, `--freestanding` |
| C | global `Cephyr.toml` | `environment = "freestanding"` or `[environment]` |
| D | selected triple Lua script | `environment = "freestanding"` in `triples/<triple>.lua` |
| E (lowest) | built-in hosted default | `environment = "hosted"` |

Rank A is the "unless a triple in `Cephyr.toml` specifies" override: it wins
even when the command line explicitly selects another environment, but only
for the triple that actually resolves after target selection. Other triples
are unaffected.

The resolved triple is the Lua target's `triple` field. `--target=auto` resolves
to the reviewed host triple, so a `[triples."x86_64-linux-gnu"]` entry applies
to an automatic x86-64 host build.

## Command line

```sh
cephyr --environment=freestanding -c boot.c -o boot.o
cephyr --freestanding -S boot.c -o boot.s
cephyr -ffreestanding -c boot.c -o boot.o
cephyr --hosted -E boot.c
```

`--environment` accepts `hosted` or `freestanding`. `--freestanding`,
`--hosted`, `-ffreestanding`, and `-fhosted` are aliases for the same
selection. Choosing contradictory explicit modes in one command is an error
(`cephyr.environment.conflict`) rather than a silent last-one-wins.

`-nostdlib`, `-nostartfiles`, `-nodefaultlibs`, and `-nostdinc` remain
independent CLI overrides of the startup, library, and header fields (a
higher-precedence `[triples."<triple>"]` entry can still override the same
field). The freestanding environment already behaves like `-nostdlib`; these
flags do not change `__STDC_HOSTED__` by themselves.

## Cephyr.toml

The global selection can be a string:

```toml
environment = "freestanding"
```

or a table:

```toml
[environment]
mode = "freestanding"          # "hosted" or "freestanding"
# environment = "freestanding" # accepted alias for mode
stdlib = "none"                # "cephyr", "system", or "none"
startup = false                # inject the packaged startup object?
libraries = false              # inject the packaged library?
include_mode = "freestanding"  # "default", "freestanding", or "none"
```

The same fields are accepted in a triple-specific table:

```toml
[triples."riscv64-unknown-elf"]
environment = "freestanding"
stdlib = "none"
include_mode = "freestanding"
```

`[triples."<triple>"]` keys must use the exact resolved triple. Unknown keys,
wrong TOML types, invalid enum values, and contradictory settings in one file
are errors. Relative path fields elsewhere in `Cephyr.toml` continue to resolve
from the configuration file's directory.

The legacy `[preprocess] hosted = true|false` key is accepted as an alias for
the global environment mode. Setting `hosted = false` now selects the
freestanding environment, including its header and runtime defaults, instead of
changing only `__STDC_HOSTED__`. Do not combine it with a different
`[environment]` mode in the same file; that is reported as
`cephyr.environment.conflict`.

## Triple Lua fields

A target bank entry may set optional environment fields:

```lua
return {
    triple = "riscv64-unknown-elf",
    architecture = "RISCV64IM",
    abi = "LP64",
    os = "none",
    environment = "freestanding",
    -- hosted = false,          -- boolean alias
    -- stdlib = "none",
    -- startup = false,
    -- libraries = false,
    -- include_mode = "freestanding",
    specification = "@archon/stdspec/riscv/rv64im.arch",
    assembler = { "@package/sandstone-as" },
    linker = { "@package/objchain", "host-link", "riscv64-unknown-elf-ld" },
    archiver = { "ar" },
    assemble_flags = { "--bank", "@bank/rv64im.symas", "-f", "elf" },
    link_flags = { "-m", "elf64lriscv" },
}
```

Fields omitted by the script inherit from the global configuration, command
line, or built-in default. A contradictory `environment` and `hosted` pair in
one script is a `cephyr.target.schema` error.

## What freestanding changes

With no higher-precedence field overriding it, the freestanding environment
sets:

| Field | Freestanding default | Hosted default |
| --- | --- | --- |
| `__STDC_HOSTED__` | `0` | `1` |
| hosted `main` diagnostics | disabled | enabled |
| `stdlib` | `none` | `cephyr` |
| startup injection | off | on |
| library injection | off | on |
| default headers | minimal freestanding set | bundled hosted tree |

Hosted-`main` rules are keyed to the environment mode: a freestanding
translation may define `_start`, define `main` with any otherwise-valid
signature, or define neither for `-S`/`-c`. `-S` and `-c` never invoke a
linker or need a runtime.

A freestanding link uses only inputs the user supplies. Pass a startup object
and a linker script or `-Wl` options as needed:

```sh
cephyr --freestanding -static -x assembler start.S -x none boot.c -o image.elf
```

To opt back into a runtime from a higher-precedence layer, name the field
explicitly. `--stdlib=cephyr` alone changes only the standard-library policy;
it does not re-enable the packaged startup object or library in a freestanding
environment:

```toml
[environment]
environment = "freestanding"
stdlib = "cephyr"
startup = true
libraries = true
```

## Default headers

`include_mode = "freestanding"` adds the bundled
`stdlib/freestanding/include` view. It contains exactly the C11 §4p6
freestanding headers: `<float.h>`, `<iso646.h>`, `<limits.h>`, `<stdalign.h>`,
`<stdarg.h>`, `<stdatomic.h>`, `<stdbool.h>`, `<stddef.h>`, `<stdint.h>`, and
`<stdnoreturn.h>`. Hosted headers such as `<stdio.h>`, `<stdlib.h>`,
`<string.h>`, and `<assert.h>` are not visible by default.

If a custom `stdlib_root` has no `freestanding/include` directory, no default
headers are added; Cephyr does not fall back to the hosted include tree. Use
`-I`/`-isystem` for project headers, or `include_mode = "default"` together with
an explicit `stdlib = "cephyr"` or `stdlib = "system"` and the corresponding
sysroot when hosted headers are intentionally required.

`include_mode = "none"` behaves like `-nostdinc` for the default tree while
still honoring explicit `-I` and `-isystem` paths.

## Diagnostics

| Code | Meaning |
| --- | --- |
| `cephyr.environment.conflict` | contradictory modes in one command or one configuration file |
| `cephyr.config.unknown-key` | unknown `[environment]` or `[triples."..."]` key |
| `cephyr.config.type` | wrong TOML type for an environment field |
| `cephyr.config.value` | invalid `stdlib`, `include_mode`, or triple key |
| `cephyr.target.schema` | invalid environment field in a triple Lua script |
| `cephyr.option` | invalid `--environment` value |

## Boundaries

This document describes environment selection, not ISO C conformance. Cephyr
still implements a C11 subset. The freestanding environment does not make the
bundled hosted libc freestanding-safe, does not add a freestanding runtime, and
does not relax any target or ABI validation.
