# Link policy and rewrite SDK

`archlld::ext::Registry` registers named trusted C++ callbacks. Policy callbacks
receive immutable `Facts` and return a bounded vector of `Proposal`. Binary
filters take a read-only `BinaryInput` and return an owned replacement, or
`std::nullopt` to explicitly drop the input. This permits pre-link binary
translation, LTO adapters and input filtering without exposing linker state.
The caller must validate the rewritten object format, ABI, and symbols before
consumption. This SDK does not implement a whole-program LTO optimizer.

Policy proposals use the following exact vocabulary:

| Action | Target | Value |
|---|---|---|
| keep / discard | section or input identity | empty |
| order | section identity | unsigned decimal or hexadecimal rank |
| align | section identity | nonzero power of two |
| entry | entry symbol | empty |
| define | symbol | unsigned integer |
| require | required symbol | empty |

Duplicate, contradictory keep/discard, invalid alignment, multiple entry,
unknown action, and over-budget proposals are rejected. The caller must
interpret identities against its actual link graph and reject unresolved,
unsupported or conflicting proposals before committing policy.

## Extens1bl

Compile with `ARCHLLD_WITH_EXTENS1BL` and link `Tourchstone::extens1bl`.
The SDK uses real Extens1bl sessions, accepting CCAMR/Lua, Lazuli/Ruby, Xtl/Tcl,
and optionally MuLL/Tilly when their adapters are built. No fallback is
performed when an interpreter is disabled. A new registry and interpreter
are used per invocation. Scripts call:

- `archlld.fact(key) -> string`: query an existing fact, error if absent.
- `archlld.has(key) -> bool`: query presence.
- `archlld.keys() -> list<string>`: ordered fact names (up to 4,095).
- `archlld.propose(action,target,value) -> bool`: append one proposed action.

For example, CCAMR:

```lua
local entry = extens1bl('archlld.fact', 'entry')
return extens1bl('archlld.propose', 'entry', entry, '')
```

Xtl:

```tcl
extens1bl archlld.propose entry [extens1bl archlld.fact entry] {}
```

Lazuli:

```ruby
extens1bl('archlld.propose', 'entry', extens1bl('archlld.fact', 'entry'), '')
```

Scripts must return a scalar result; proposals are collected independently.
No proposal survives a failing evaluation or failed native callback. Native
callback count and transport bytes are bounded, but Extens1bl does not provide
a universal interpreter instruction or memory quota. Use only trusted scripts
or an independently confined process. The SDK registers no host shell commands;
the interpreter's own standard library may expose host capabilities.

## Unix LD script compatibility

`parse_ld` supports a deliberately small, fail-closed grammar:

```ld
ENTRY(_start)
INPUT(main.o helper.o)
SECTIONS {
  .text 0x401000 : { KEEP(init.o(.init)) *(.text .text.*) }
  .data : { *(.data) }
  /DISCARD/ : { *(.note*) }
}
```

The parser returns typed data (entry, input paths, ordered output sections,
optional integer addresses, ordered filename and input-section selectors).
Selectors support bytewise `*` and `?`, and `KEEP` marks explicit retention.
The parser accepts C-style comments, optional semicolons and quoted literal
input names (no escapes). It does not open files or evaluate linker script
expressions, assignments, memory regions, PHDRS, search paths or INCLUDE;
unsupported directives fail with an exception. INPUT provides names only:
the linker decides search/authorization and performs actual object loading.
``/DISCARD/`` is a requested output-section disposition, not a command.

## Analysis-driven linking and compiler adapters

The public `archlld::Pipeline` performs trusted input filters, preliminary
link analysis, whole-program object transformations and checked final policy
application. A compiler can use the preliminary symbol-resolution and section
facts to generate replacement object files from LTO IR. The linker never
claims that a compiler-produced transformation preserves behavior merely
because the output is a valid object. A binary-to-binary translator can be
registered with the same interface.

The `llx` scripting language selector invokes the sfsexp graph rule bank:

```lisp
(policies
  (rule (section ?name ?module ?size ?flags)
        (when ge ?size 64)
        (align ?name 32))
  (rule (section .text.hot ?module ?size ?flags)
        (order .text.hot 0)))
```

Use `archlld link --script llx rules.sexp -o image input.o`.
The facts are section name/module/size/ELF permission flags; the guard
operators are eq, lt, ge. Pattern-bound actions are validated and
deduplicated. A discard is only accepted if the conservative reachability
pass actually removes the requested local executable section. Numeric
ordering is stable within a permission group. Explicit LD addresses are
checked as placement constraints; unsupported or unsatisfied requests fail
closed rather than silently ignoring them. Section policy identifies names
globally, not distinct same-name members; this is not full GNU LD semantics.
If the first selector to match a section name selects only some of its
same-name input sections, `unix_link` rejects the script rather than silently
applying the selection to every member. A selector covering all members, such
as `*(.text)`, remains supported.

`profile_order` accepts per-section measured counts and produces a descending
hotness order for layout. `speculate` checks up to 64 policy alternatives,
chooses by byte size then mapped size and stable index, and publishes none.
A caller can journal the selected result and its profile separately.

The same whole-program boundary is available through
`archlld_transform_link` in the C11 ABI, and `Engine.transform_link` in Python.
The callback receives immutable input bytes and a preliminary JSON report.
It returns replacement object files, which the engine copies, revalidates,
links and (under proof-required policy) certifies for supported arithmetic
obligations. The callback owns its input IR, objects and semantic contract.
