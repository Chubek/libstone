# Standalone font/resource building blocks

`font_resources.lua` returns `new(vm)`, which creates a per-VM service. The
driver bundles it and installs it as `vm.font_resources`. The service itself
does not validate resource instances or font dictionaries. `findfont` and
`undefinefont` use the mappings; defining fonts is not yet implemented.

`put(category, key, value, global)`, `get(category, key, global)`, and
`remove(category, key, global)` operate on explicitly selected local or global
mapping tables. Category and key must already be normalized Lua name strings;
`global` must be a boolean. `get` returns `value, nil, true` when present,
including when the value is false, and nil when absent. These are storage
primitives, not implementations of the resource lookup, category, VM access,
or resource-definition rules of PostScript. In particular they do not
enforce global-to-local reference restrictions.

`checkpoint()` returns an opaque token. `rollback(token)` restores the local
mapping snapshot and invalidates that token and all later tokens. Global
mappings are unaffected. Snapshots preserve resource identity; they do not
restore mutations to the resource objects themselves. The eventual VM save and
restore service must coordinate these mappings with the rest of VM, including
global VM and invalidrestore checks. These methods alone are not PostScript
`save` and `restore`.

`font_matrix(font_matrix, transform)` multiplies two six-element readable VM
array views in the order used by `makefont` (PLRM third edition, `makefont` and
`concatmatrix` entries). It returns six fresh Lua numeric values, or nil and an
error. It does not allocate or register a font, insert FID or OrigFont, handle
composite-font descendants, or change either input.

Test from the repository root using the skill's compiled `check` executable:

```
python3 quoinstone/postscript/tests/font-resources.py /path/to/check
```
