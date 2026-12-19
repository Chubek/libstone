# Named resources and fonts

`font_resources.lua` returns `new(vm)`, which creates a per-VM service. The
driver bundles it and installs it as `vm.font_resources`. `definefont` validates
font dictionaries and registers them for `findfont` and `undefinefont`.
`makefont` and `scalefont` create transformed font dictionaries. `setfont`
selects one in the graphics state.

Text operators call a Type 3 font's `BuildGlyph` or `BuildChar` procedure.
`setcharwidth` and `setcachedevice` supply glyph advances; glyph painting uses
the recording device and `stringwidth` suppresses glyph marks. Glyphs run
without a glyph cache.

`defineresource`, `findresource`, `undefineresource`, `resourcestatus`, and
`resourceforall` share the per-VM registry (PLRM third edition, §3.9).
Program-defined entries have status `0` and unknown size (`-1`). In local
allocation mode, a local entry shadows a global entry; global mode sees only
global entries. Global definitions and removals also clear any matching local
entry. `save` and `restore` rewind local registry changes.

`ProcSet`, `Encoding`, `Form`, `Pattern`, `ColorSpace`, `Halftone`, and
`ColorRendering` store instances of
the corresponding object type; registration does not validate the contents
of graphics dictionaries. The standard encoding vectors are available by name
in `systemdict` and initially in `Encoding`. `FontType` exposes types 0 and 3
as implicit, nonmodifiable instances.

`/Generic /Category findresource` supplies the in-memory implementation for
new categories. Its dictionary can be copied in global VM and given an
`InstanceType` before registration in `Category`. A global category
implementation can also provide its own procedures or operators. Other standard
categories are unavailable unless installed by the program. The VM does not
provide a read-only access attribute for `gstate` objects.

## Composite fonts backed by base fonts

`composefont` implements the FMapType 9 path from PLRM §§5.10 and 5.11.4–5.11.5.
It registers a fresh Type 0 font under the given key. The CMap may be given
directly or by resource name/string. Descendants must be registered base fonts
(Type 3, or Type 1 where enabled), supplied as dictionaries or resource
names/strings.

The `CIDInit` `ProcSet` exposes `begincmap`, `endcmap`, `usefont`,
`begincodespacerange`, `endcodespacerange`, `beginbfchar`, and `endbfchar`.
For example, with an existing `/Leaf` font:

```postscript
/CIDInit /ProcSet findresource begin
8 dict begin
begincmap
/CMapName /ExampleMap def
/CMapType 1 def
/CIDSystemInfo [null] def
1 begincodespacerange <8000> <80FF> endcodespacerange
1 beginbfchar <8041> /A endbfchar
endcmap
CMapName currentdict /CMap defineresource pop
end end
/Example /ExampleMap [/Leaf] composefont setfont
<8041> stringwidth
```

Codespace bounds are bytewise and may have one through four bytes. A `bfchar`
block maps individual codes to glyph names or one-byte codes. `usefont`
selects a zero-based descendant index; each descendant uses a single kind of
selector. An unmapped or invalid input code uses `.notdef` from descendant
zero. The limits are 256 codespace ranges and 65,535 input mappings, subject
to the VM's execution and operand stack limits. Composite matrix and writing
mode apply when painting or measuring a glyph; a Type 3 descendant can read
the selected leaf with `currentfont` and the composite with `rootfont`.

The supported `CIDSystemInfo` representation is an array of `null` entries
for base fonts. CIDFont descendants, CID and notdef mappings, range mappings
(`bfrange`), CMap inheritance and per-descendant matrices are unavailable, as
are preinstalled CMaps, nested composites, legacy `FMapType` algorithms, and
direct registration of a hand-built Type 0 dictionary. This subset does not
implement Adobe CIDFont programs.

## Host-supplied catalog

An embedder can supply `ResourceSource` entries through
`SessionOptions::resources` in `<postscript/session.hpp>`:

```cpp
using namespace quoinstone::postscript;
SessionOptions options;
options.resources = {
    {"ProcSet", "HostSettings", "<< /Version 1 /Enabled true >>"},
    {"Font", "CatalogBox", font_source}, // PostScript value bytes read by the host
};
Session session(options);
session.evaluate("/CatalogBox findfont 12 scalefont setfont");
```

Each entry contains a category, a name, and bytes authorized by the host. The
session owns a snapshot of the catalog, including across `reset()`. The
default catalog is empty, including for `evaluate()` and `quoin-ps`. The VM
uses exact name/string matching, does not scan font directories, and never
converts resource names into host paths. Catalog entries are unavailable
through `file`. Host code may read files of its choosing before supplying
their contents. Catalogs accept up to 256 unique entries with nonempty
category/name strings of up to 127 bytes and 1–65,536 source bytes per entry.
Invalid entries and duplicate keys are rejected at session construction with
`std::invalid_argument`.

The source describes one object using the regular PostScript scanner.
Supported values are numbers, `true`, `false`, `null`, literal names, strings,
procedures, and nested `[...]` arrays and `<<...>>` dictionaries. Immediate
names (`//Name`) resolve in `systemdict`. The VM builds a global object without
executing source tokens during loading; procedure literals are retained for
later use. For example, an external Type 3 font can use `//StandardEncoding`
and a `BuildGlyph` procedure referencing the usual text and graphics operators.
See `tests/resource-catalog-font.ps` for a font covering glyph `A`.
Self-defining PostScript resource programs, Type 1/CFF, TrueType, OpenType,
composite/CID fonts, and substitutions for missing fonts are outside this
format.

The in-memory resource is found first when visible in the current allocation
mode. `findresource` and `findfont` load catalog entries on demand, validate
them with the normal category rules, and reuse the global instance on later
lookups. A local definition can shadow a loaded global instance.
`resourcestatus` and `resourceforall` discover entries without parsing them.
Status `2` means available in the catalog; status `1` means loaded into VM.
Both report unknown VM size (`-1`). Enumeration groups instances by status and
reports each visible key once. A failed parse or definition leaves the
resource unloaded. Catalog discovery works for the native categories (except
`Category`, `FontType`, and `FMapType`) and for categories using the native `Generic`
methods. There is no `ResourceFileName` mapping or automatic eviction;
global `undefineresource` or a session reset clears the loaded instance so it
can be loaded again.

## Optional Standard 14 compatibility

Configure Postscript with a FreeType development installation and an installed
URW Base35 **Type 1** directory, for example:

```sh
cmake -S quoinstone/postscript -B build/postscript \
  -DPOSTSCRIPT_TYPE1_FONT_DIR=/usr/share/ghostscript/Resource/Font
cmake --build build/postscript
printf '%s\n' '/Helvetica findfont 12 scalefont setfont (Hello) stringwidth' |
  build/postscript/quoin-ps
```

The CLI and SDK expose Courier, Helvetica, Times (four styles each), Symbol,
and ZapfDingbats through `findfont` and `Font` resources. They use the matching
Nimbus Mono PS, Nimbus Sans, Nimbus Roman, Standard Symbols PS, and D050000L
faces. The directory can contain Ghostscript's extensionless files or the
standalone URW `.t1` files. Only recognized faces present in that host directory
are available. Keep the directory installed at the configured path when running
the CLI or a linked SDK consumer. This option is off by default; no fonts are
copied or bundled. The host font package retains its own license; for example,
Ghostscript distributes its font files under AGPL with a document embedding
exception. FreeType provides the Type 1 loader.

An in-memory definition or a configured host catalog entry takes precedence
over the same Standard 14 name. As with other external resources, the status
changes from `2` (available) to `1` (loaded in global VM) on lookup. The built-in
catalog is restricted to fixed filenames; guest resource names never become
filesystem paths.

The standard text operators use unhinted Type 1 advances and cubic outlines
from the installed faces, including their `.notdef` glyphs. Latin faces use
`StandardEncoding`; Symbol and ZapfDingbats retain the fonts’ own encodings.
`show` records filled outlines, `charpath` appends the outlines without
painting, and `stringwidth` measures advances without building outlines in
PostScript. The face is retained by `scalefont` and `makefont`.

Guest code can copy a hosted Type 1 dictionary, replace `Encoding` with a
readable array or packed array of names, and register it with `definefont`.
The original dictionary and encoding are unaffected. `CharStrings` and
`Private` are opaque dictionaries shared by the copy and the original; they
identify the same FreeType face whether the copy retains or omits `FID`.
Characters mapped to absent glyph names use that face's `.notdef`.
Registration and the new font dictionary obey normal local/global VM and
save/restore rules.

The exposed dictionaries also provide `FontName`, `FontType`, `PaintType`,
`FontMatrix`, `FontBBox`, and `FID`. The guest can reencode a hosted font but
cannot supply its own Type 1 glyph program or change the native metrics or
painting mode. `/FontType` resource discovery advertises types that can be
defined directly in the guest.

## Host-supplied Type 1 bytes

Build with `-DPOSTSCRIPT_ENABLE_TYPE1=ON` and FreeType. A configured
`POSTSCRIPT_TYPE1_FONT_DIR` also enables this SDK feature. No URW installation
is needed to use caller-supplied fonts. Pass the binary font contents when
constructing a session:

```cpp
quoinstone::postscript::SessionOptions options;
options.type1_fonts.push_back({"DocumentFont", std::move(font_bytes)});
quoinstone::postscript::Session session(std::move(options));
auto result = session.evaluate(
    "/DocumentFont findfont 12 scalefont setfont (Hello) stringwidth");
```

`font_bytes` is a `std::string` containing a PFA or PFB face read by the host.
FreeType opens the data from memory; the guest sees only its named `Font`
resource and cannot access the bytes through `file` or request a host path.
The session retains its own catalog across `reset()`. An in-VM definition or
`SessionOptions::resources` entry takes precedence over that catalog, which
in turn overrides any configured Standard 14 face with the same name.
`resourcestatus` and `resourceforall` discover the supplied names; the font
dictionary enters global VM on first lookup, just as for Standard 14 faces.

Supported faces are FreeType Type 1 (not CFF or Type 42), `PaintType` 0, with
1000 units per em, glyph names, a normalized identity linear font matrix,
and either Adobe StandardEncoding or an Adobe custom encoding array. The
latter is exposed as 256 glyph names, with absent mappings represented as
`.notdef` (PLRM third edition, sections 5.2–5.3). Custom glyph names in the
encoding must be 1–127 printable nonspace ASCII bytes. This uses the same
horizontal metrics, unhinted cubic outlines, and synthetic read-only base
font dictionary as the Standard 14 backend. The dictionary's `FontName` is
the catalog name. Guest parsing of PFA/PFB is outside this interface.

The SDK accepts at most 64 faces, up to 4 MiB each and 32 MiB total. Names
must be unique in the byte catalog and consist of 1–127 printable nonspace
ASCII bytes. Invalid entries or unsupported faces raise `std::invalid_argument`
at construction, as does a nonempty catalog supplied to a build without
FreeType support.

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
