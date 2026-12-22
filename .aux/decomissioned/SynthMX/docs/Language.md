# SynthMX language

Specs are byte-oriented and may contain UTF-8. Comments begin with `#`
outside strings. Identifiers match `[A-Za-z_][A-Za-z0-9_]*`. Strings are
double-quoted, preserve source bytes, and accept `\n`, `\r`, `\t`, `\0`,
`\"`, and `\\` escapes. Unescaped LF ends the source line and is not allowed
inside a string. Diagnostics report one-based line and byte column.

## Structured syntax (version 2)

Start the spec with `version 2;` (a newline may replace the semicolon).
Within the program, newlines are whitespace. Simple declarations, grammar
rules, and fixture fields end in semicolons. Blocks use braces.

```ebnf
program     = "program" identifier "{" {declaration} "}" ;
declaration = "source" ("stdin" | "directory") ";"
            | "cli" "{" {binding} "}"
            | "capabilities" "{" {capability} "}"
            | "grammar" "{" {rule} "}"
            | "synthesize" identifier ";"
            | "depth" unsigned ";"
            | "budget" unsigned unsigned unsigned ";"
            | "fixture" identifier "{" {field} "}" ;
rule        = identifier ":" type "=" alternative {"|" alternative} ";" ;
alternative = identifier "(" [holes] ")" | literal ;
literal     = string | unsigned | names | flag ;
names       = "[" [string {"," string}] "]" ;
flag        = "true" | "false" ;
holes       = identifier {"," identifier} ;
type        = "Bytes" | "Count" | "Names" | "Flag" ;
field       = "input" ":" string ";"
            | "all" ":" flag ";"
            | "names" ":" names ";"
            | "stdout" ":" string ";" ;
```

Declare either a `cli` block or a `source` declaration, one grammar block,
and one synthesis root. With `source stdin`, a fixture requires exactly
`input` and `stdout`; with `source directory` it requires exactly `all`,
`names`, and `stdout`. Fixture names must be unique. Fixture blocks may
appear before `source` or `cli`.

Literal alternatives are typed by their syntax: `Bytes` are strings,
`Count` is an unsigned decimal integer from 0 to 18446744073709551615,
`Names` is a list of byte strings in the given order, and `Flag` is `true`
or `false`. Literal alternatives are depth-zero terms. Operation arguments
refer to holes; define a hole with a literal alternative to pass a constant
to an operation. The same hole can appear in more than one declaration if
its type agrees and it does not repeat an alternative.

Recursive productions may refer to later rules or to themselves. The
synthesis root must have a finite derivation, though that derivation may
exceed the selected search budget. For example, `out: Bytes = newline(out);`
has no finite derivation; adding `| stdin()` in a stdin program makes it
productive. See [`pad.smx`](../examples/pad.smx) for a complete example.

### Declared CLI and invocation fixtures

```ebnf
binding    = "stdin" ";"
           | "directory" identifier ["=" string] ";"
           | "option" "all" "=" names ";" ;
cli-field  = "args" ":" names ";"
           | "input" ":" string ";"
           | "filesystem" "{" {fs-entry} "}"
           | "stdout" ":" string ";"
           | "stderr" ":" string ";"
           | "status" ":" unsigned ";" ;
fs-entry   = "directory" string "=" names ";"
           | "file" string "=" unsigned ";"
           | "symlink" string ";" ;
```

In a `cli` block each binding is optional and may appear once. `stdin;`
enables `stdin()`. The directory binding declares a single positional path
argument, enables `entries()`, and makes the argument optional if it has a
default path. A declared default path must be nonempty and NUL-free. The `option all`
binding declares one Boolean switch with one or more distinct aliases and
enables `all()`. It is false until an alias is seen; repeats are idempotent.
Aliases must match `-[A-Za-z0-9]` or `--[A-Za-z0-9][A-Za-z0-9-]*` and
are matched exactly, including their dashes. Options can occur before or
after the path, and `--` ends option parsing. A bare `-` is a positional
argument. Short option grouping and option values are unsupported.

A `cli` program uses `cli-field` in place of `field` in each fixture.
`args` supplies argument strings, excluding the executable name and with no
embedded NUL. `input` supplies stdin bytes if stdin is declared. `filesystem`
is a snapshot mapping exact path strings to directories, regular files,
or symlinks. Each key must be nonempty, NUL-free, and unique across entry
types. Directory records enumerate child names; file records give byte sizes
as `Count` values. Symlink records have no target. Filesystem fixtures
require a directory binding.
Omitted inputs default to empty. As with `source directory`, `.` and `..`
are prepended to the supplied entry list.

A fixture compares stdout and stderr byte for byte and checks the exit
status (0–255). Omitted output fields default to empty bytes or status
zero, and at least one of the three output fields must be explicit. A
successful term produces stdout, empty stderr, and status zero. Argument
errors return status 2; input errors such as a missing directory return
status 1. In either case the term is bypassed, stdout is empty, and stderr
starts with the declared program name followed by `: `. For example,
`list_names: unknown option --all\n` and
`list_names: directory not found: absent\n` are expected stderr strings
in [`list-cli.smx`](../examples/list-cli.smx).

### Filesystem capabilities

```ebnf
capability = ("metadata" | "traversal") ";" ;
```

In a program with a `cli` directory binding, a single `capabilities` block
can grant `metadata` and/or `traversal`. Metadata enables `file_kind` and
`file_size`; traversal enables `walk`. The compiler checks every production
for its required capability. The original bindings still enable `stdin`,
`entries`, and `all` without a capabilities block.

The filesystem operations act below the directory selected by the CLI.
`file_kind` and `file_size` take a relative path built from nonempty
slash-separated components; `.` and `..` components and NUL are invalid.
`file_kind` returns `file`, `directory`, `symlink`, or `other` as bytes.
`file_size` returns the byte size of a regular file. It fails on directories,
symlinks, and other kinds. `walk` returns descendant paths relative to the
selected directory, sorted by raw bytes. It includes directories, dot names,
and symlinks as entries, and does not descend into symlinks. Traversal has
a limit of 4096 entries and 64 path components.

The host resolves the selected directory as in the declared CLI. Descendant
symlinks are inspected without following them; a symlink in a metadata
path's intermediate components is an error. Operations also fail for
missing entries, filesystem read errors, and traversal limits. These errors
leave stdout empty and return status 1 with a program-prefixed diagnostic.
For example, the diagnostic body is `path not found: PATH` for a missing
descendant, `symlink ancestor: PATH` for a symlink prefix, and
`not a regular file: PATH` when requesting the size of another kind.

For in-memory effects, give each inspected child a record of the appropriate
type and include it in its parent's directory list. Child keys are formed by
appending `/name` to the parent key, using its trailing `/` if already
present: for selected path `.`, the key for `sub/file` is `./sub/file`.
Existing directory-only fixtures still work with `entries`. Traversing or
inspecting an unrecorded child reports it as missing. See
[`walk.smx`](../examples/walk.smx) for a traversal example.

## Legacy syntax (unversioned)

Existing files use one declaration per line:

```ebnf
declaration = "program" identifier
            | "source" ("stdin" | "directory")
            | "rule" identifier ":" type "=" identifier "(" [holes] ")"
            | "synthesize" identifier
            | "depth" unsigned
            | "budget" unsigned unsigned unsigned
            | "case" string "=>" string
            | "case" ("true" | "false") "[" [names] "]" "=>" string ;
holes       = identifier {"," identifier} ;
names       = string {"," string} ;
type        = "Bytes" | "Count" | "Names" | "Flag" ;
```

The source must precede cases. Exactly one program, source and synthesis
root are required.

## Types, operations and fixtures

Both versions require at least one fixture or case and a `Bytes` synthesis
root. Each alternative for a hole must have the hole's declared type,
and each operand hole must match the operation's signature.

| Operation | Signature | Meaning |
| --- | --- | --- |
| `stdin` | `() -> Bytes` | All stdin bytes |
| `entries` | `() -> Names` | Names in one directory |
| `walk` | `() -> Names` | Sorted descendant paths (requires `traversal`) |
| `file_kind` | `Bytes -> Bytes` | Kind of a descendant (requires `metadata`) |
| `file_size` | `Bytes -> Count` | Byte size of a regular descendant file (requires `metadata`) |
| `all` | `() -> Flag` | Whether the declared switch is set (`-a` or `--all` for `source directory`) |
| `size` | `Bytes -> Count` | Byte length |
| `lines` | `Bytes -> Count` | Number of LF bytes |
| `words` | `Bytes -> Count` | Runs separated by ASCII whitespace |
| `visible` | `(Names, Flag) -> Names` | Remove dot names unless the flag is true |
| `sort` | `Names -> Names` | Ascending bytewise sort |
| `reverse` | `Names -> Names` | Reverse order |
| `decimal` | `Count -> Bytes` | Unsigned decimal digits |
| `newline` | `Bytes -> Bytes` | Append one LF |
| `listing` | `Names -> Bytes` | Append each raw name followed by LF |

With `source`, fixtures supply the stdin bytes or the all flag and
directory names in encounter order, with implicit `.` and `..` prepended.
These fixtures check exact stdout bytes. Supplied directory entries in
either fixture form must be nonempty and unique, with no slash or NUL,
and must not be `.` or `..`. A `Names` literal in the grammar has no such
filesystem restrictions. Use multiple orderings when order is part of the
requirement.

## Execution and search

The existing `source stdin` CLI accepts zero arguments. `source directory`
accepts a single optional path, defaults to the current directory, and
supports `--` to stop option parsing. These source forms retain their
original exit code 1 on runtime errors.

The depth default is 8 and the maximum is 32. Terminals have depth 0.
The three budget numbers are steps, candidate constructions and work units,
with defaults and maxima of 20000, 20000 and 200000. Term size is capped at
256 tree nodes. LibSynth returns a limit if it encounters an over-budget
construction. Found means a term passed the supplied cases. A limit means
search stopped before reaching a fixed point.
