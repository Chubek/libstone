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

Declare one source, one grammar block, and one synthesis root. A stdin
fixture requires exactly `input` and `stdout`; a directory fixture requires
exactly `all`, `names`, and `stdout`. Fixture names must be unique, and
fixture blocks may appear before the source declaration.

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
| `all` | `() -> Flag` | Whether `-a` or `--all` is set |
| `size` | `Bytes -> Count` | Byte length |
| `lines` | `Bytes -> Count` | Number of LF bytes |
| `words` | `Bytes -> Count` | Runs separated by ASCII whitespace |
| `visible` | `(Names, Flag) -> Names` | Remove dot names unless the flag is true |
| `sort` | `Names -> Names` | Ascending bytewise sort |
| `reverse` | `Names -> Names` | Reverse order |
| `decimal` | `Count -> Bytes` | Unsigned decimal digits |
| `newline` | `Bytes -> Bytes` | Append one LF |
| `listing` | `Names -> Bytes` | Append each raw name followed by LF |

A stdin fixture supplies input bytes. A directory fixture supplies the all
flag and directory names in encounter order, with implicit `.` and `..`
prepended. Supplied directory names must be nonempty and unique, with no
slash or NUL. A `Names` literal in the grammar is a value and has no such
filesystem restrictions. Each fixture checks exact stdout bytes. Use
multiple orderings when order is part of the requirement.

## Execution and search

The stdin CLI accepts zero arguments. The directory CLI accepts a single
optional path, defaults to the current directory and supports `--` to stop
option parsing. Runtime exceptions become stderr diagnostics and exit code 1.

The depth default is 8 and the maximum is 32. Terminals have depth 0.
The three budget numbers are steps, candidate constructions and work units,
with defaults and maxima of 20000, 20000 and 200000. Term size is capped at
256 tree nodes. LibSynth returns a limit if it encounters an over-budget
construction. Found means a term passed the supplied cases. A limit means
search stopped before reaching a fixed point.
