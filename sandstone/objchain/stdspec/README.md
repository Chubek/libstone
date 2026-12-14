# ObjChain stdspec v1
The native host runs the bundled prelude in Xtl and evaluates a trusted script
in a fresh interpreter. A script describes one relocatable object. It does not
choose final virtual addresses or invoke a linker.

- `obj::target elf64-x86-64` optionally asserts the only supported target.
- `obj::section name progbits|nobits {flags...} alignment` creates and selects a
  uniquely named section. Flags are `alloc`, `write`, and `exec`; alignment
  is a positive power of two in bytes. W+X is rejected by this frontend.
- `obj::bytes hex` appends initialized bytes. `obj::zero count` appends zero
  bytes or expands the selected NOBITS section without file contents.
- `obj::symbol name ?local|global|weak? ?notype|object|function? ?size?`
  declares a symbol at the current section offset.
- `obj::import name ?global|weak?` declares an undefined symbol.
- `obj::reloc offset kind symbol ?addend?` refers to a section-relative byte
  offset and a declared symbol, including forward references. Kinds are
  `ABS64`, `ABS32`, `ABS32S`, `PC32`, `PC64`, `PLT32`, and `NONE`.

Numeric operands to the native builder are decimal; use Tcl `expr` for
arithmetic or hexadecimal constants. Script errors or invalid object records
abort emission. Programs are trusted Tcl, **not sandboxed configurations**.

## Link plans

Use a separate script with `objchain link-spec PLAN.txl OUTPUT`. Declare
`link::mode static` or `link::mode relocatable`, then one or more
`link::input path` commands. Relative paths start at the plan directory and
input order is preserved. Static mode accepts one optional `link::entry name`
(default `_start`). The output path is supplied by the CLI, not the script.
A plan is fully evaluated before any linker output is written.
