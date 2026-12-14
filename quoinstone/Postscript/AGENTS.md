# Extending Postscript

Use the repository skill at .opencode/skills/postscript-to-ccamr/SKILL.md.
Work from the libstone root. Use the skill's scripts/guide.py for reference text.
Its audit uses a misspelled destination. For coverage, use the local audit below.

`python3 quoinstone/Postscript/tools/audit.py`
The guide lives under .aux/sources-of-truth/postscript-guide. Check conflicting
descriptions against the PostScript Language Reference, third edition.

* Keep one executable module per operator in Commands. Keep the exact guide
  stamp, one PSCommand targeting local function apply and one PSStack per overload.
  Return {name=..., apply=apply}. Runtime names can differ from filenames.
* Use vm.stack as a dense one-based stack. Preserve false and the per-VM null
  and mark sentinels. Validate operands, access and final depth against vm.limit
  before mutation. Return true or nil and the PostScript error name.
* Keep operator semantics in CCAMR. The host owns the module bundle, metadata
  checks, capability limits and public API. Never evaluate guest text as Lua.
* Use the skill's checker for operator contracts, including alias identity,
  untouched prefixes, underflow and overflow. Exercise registration through
  the driver too. Audit stamps alone only establish reference provenance.
* Extend scanning with literal names, nested strings and procedures before
  implementing execution frames and dictionary lookup. Give composites shared
  storage and explicit access rights. Add graphics state and a recording device
  before connecting paths to a renderer. Route guest I/O through VM services.
  Keep unsupported commands undefined until their prerequisites exist.
