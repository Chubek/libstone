-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/dict/index.html sha256=1ba60a27bb07ddd6b648237c20ba98e2592925a9d9d89dc28ff1e2cc9eb05549
{!PSCommand#apply:"dict"}
{!PSStack:"int -> dict"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local size = vm.scalar_value(s[n])
  if math.type(size) ~= "integer" then return nil, "typecheck" end
  if size < 0 or size > vm.max_composite_length then return nil, "limitcheck" end
  s[n] = vm.dictionary_new(size)
  return true
end
return {name = "dict", apply = apply}
