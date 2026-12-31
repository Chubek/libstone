# Extens1bl rewrite provider

`asdl::rewrite::script(root, language, source, limits)` creates an isolated native
Extens1bl registry and interpreter for one invocation. Languages are CCAMR
(`ccamr` or `lua`), Lazuli (`lazuli` or `ruby`) and Xtl (`xtl` or `tcl`);
names are ASCII case insensitive. An unavailable interpreter fails explicitly,
and the Lua alias means **CCAMR**, never the vendored Lua driver.

Scripts operate on canonical S-expression terms. A value is a string
containing exactly one term. Via Extens1bl's ordinary bridge, scripts can use:

| Function | Signature | Meaning |
|---|---|---|
| `asdl.input` | `() -> string` | The immutable original serialized root |
| `asdl.is_list` | `(string) -> bool` | Is the term a list? |
| `asdl.atom` | `(string) -> string` | Atom text; rejects lists |
| `asdl.make_atom` | `(string) -> string` | Make an atom with common parser restrictions |
| `asdl.children` | `(string) -> list<string>` | Immediate list children, canonically rendered; rejects atoms |
| `asdl.list` | `(list<string>) -> string` | Construct a list from individual terms |
| `asdl.submit` | `(string) -> bool` | Propose the only replacement root |

Each script must call `asdl.submit` exactly once (including identity passes).
The top-level result must be a scalar; it is not the AST result. Input is
never mutated. A proposal is not returned until the interpreter completes
successfully; duplicate submissions and native callback failures abort the
whole operation, even if a script catches a native error. The caller must
reconstruct/validate the ASDL tree and recheck all semantic types before
committing it. This is not a proof of behavioral equivalence.

For an identity pass:

```lua
return extens1bl('asdl.submit', extens1bl('asdl.input'))
```

```ruby
extens1bl('asdl.submit', extens1bl('asdl.input'))
```

```tcl
extens1bl asdl.submit [extens1bl asdl.input]
```

For a generic list term `(Add (Num 2) (Num 3))`, a structural CCAMR pass can
obtain the first child and duplicate the second:

```lua
local fields = extens1bl('asdl.children', extens1bl('asdl.input'))
return extens1bl('asdl.submit', extens1bl('asdl.list',
    {fields[1], fields[2], fields[2]}))
```

The example illustrates the generic wire API; actual ASDL AST encodings may
carry additional field, type and provenance metadata that must be preserved.

## Resource and trust boundary

The term parser checks common depth/node limits on input, constructed terms
and submitted results. `Limits.steps` bounds native callback count; each
transport string/script source is at most 1 MiB, total counted native transport
per invocation is at most 16 MiB, and a single transported child list is limited
to 4,095 entries. These are additional to Extens1bl's own marshalling limits.
Extens1bl does **not** presently expose a portable VM instruction/deadline or
allocator quota covering all three interpreters. Native callback limits do not
stop a script that loops entirely inside a VM. Scripts must consequently be
trusted or run inside an externally bounded process; this provider is not a
sandbox. It does not expose host AST pointers or register arbitrary host
callbacks. Existing vendor-Lua logistics/refinement drivers are a separate
compatibility facility, not a fallback for this provider.
