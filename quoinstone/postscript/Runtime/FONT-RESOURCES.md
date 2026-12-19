# Named resources and Type 3 fonts

`font_resources.lua` returns `new(vm)`, which creates a per-VM service. The
driver bundles it and installs it as `vm.font_resources`. `definefont` validates
guest-defined Type 3 fonts and stores them for `findfont` and `undefinefont`.
`makefont` and `scalefont` create transformed font dictionaries. `setfont`
selects one in the graphics state.

Text operators call a Type 3 font's `BuildGlyph` or `BuildChar` procedure.
`setcharwidth` and `setcachedevice` supply glyph advances; glyph painting uses
the recording device and `stringwidth` suppresses glyph marks. Glyphs run
without a cache. No font files, preloaded fonts, or composite/CID fonts are
available.

`defineresource`, `findresource`, `undefineresource`, `resourcestatus`, and
`resourceforall` share the per-VM registry (PLRM third edition, §3.9).
Program-defined entries have status `0` and unknown size (`-1`). In local
allocation mode, a local entry shadows a global entry; global mode sees only
global entries. Global definitions and removals also clear any matching local
entry. `save` and `restore` rewind local registry changes.

`Font` uses the Type 3 validation path. `ProcSet`, `Encoding`, `Form`,
`Pattern`, `ColorSpace`, `Halftone`, and `ColorRendering` store instances of
the corresponding object type; registration does not validate the contents
of graphics dictionaries. The standard encoding vectors are available by name
in `systemdict` and initially in `Encoding`. `FontType` exposes the supported
Type 3 font capability as an implicit, nonmodifiable instance.

`/Generic /Category findresource` supplies the in-memory implementation for
new categories. Its dictionary can be copied in global VM and given an
`InstanceType` before registration in `Category`. A global category
implementation can also provide its own procedures or operators. There is no
external resource discovery, automatic loading, or resource file-name mapping.
Other standard categories are unavailable unless installed by the program.
The VM does not provide a read-only access attribute for `gstate` objects.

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
mappings are unaffected. Snapshots preserve resource identity; the VM's
`save_restore.lua` separately restores the objects' backing storage.

`font_matrix(font_matrix, transform)` multiplies two six-element readable VM
array views in the order used by `makefont` (PLRM third edition, `makefont` and
`concatmatrix` entries). It returns six fresh Lua numeric values, or nil and an
error. The font transformation service uses those values to construct a derived
dictionary without mutating the original.

Test from the repository root using the skill's compiled `check` executable:

```
python3 quoinstone/postscript/tests/font-resources.py /path/to/check
```
