# SynthMX 0.1 language

A UTF-8 or byte-oriented spec contains one declaration per line. Comments
begin with `#` outside strings. Identifiers match `[A-Za-z_][A-Za-z0-9_]*`.
Strings preserve source bytes and recognize escapes for newline, carriage
return, tab, NUL, quote and backslash.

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

Exactly one program, source and synthesis root are required. The source must
precede cases. At least one case is required. Each alternate rule for a hole
must declare the same type. Rules may refer to later rules or recurse.
The synthesis root must have type `Bytes`.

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

A stdin case supplies input bytes. A directory case supplies the all flag
and directory names in encounter order, with implicit `.` and `..` prepended.
Names must be nonempty and unique, with no slash or NUL. Each case checks exact
stdout bytes. Use multiple orderings when order is part of the requirement.

The stdin CLI accepts zero arguments. The directory CLI accepts a single
optional path, defaults to the current directory and supports `--` to stop
option parsing. Runtime exceptions become stderr diagnostics and exit code 1.

The depth default is 8 and the maximum is 32. Terminals have depth 0.
The three budget numbers are steps, candidate constructions and work units,
with defaults and maxima of 20000, 20000 and 200000. Term size is capped at
256 tree nodes. LibSynth returns a limit if it encounters an over-budget
construction. Found means a term passed the supplied cases. A limit means
search stopped before reaching a fixed point.
