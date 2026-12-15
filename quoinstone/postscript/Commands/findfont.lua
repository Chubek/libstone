-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/findfont/index.html sha256=10bb1b0c5b0886c906f04e2376c8752e26b155cb3de314e52f3058e0124eb009
{!PSCommand#apply:"findfont"}
{!PSStack:"key -> font"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local key = s[n]
  if type(key) ~= "string" and not vm.name_is(key) and vm.composite_kind(key) ~= "string" then
    return nil, "typecheck"
  end
  local err
  key, err = vm.dictionary_key(key)
  if err then return nil, err end
  local value, found
  if not vm.currentglobal then
    value, err, found = vm.font_resources.get("Font", key, false)
  end
  if not found then
    value, err, found = vm.font_resources.get("Font", key, true)
  end
  if err then return nil, err end
  if not found then return nil, "invalidfont" end
  s[n] = value
  return true
end
return {name = "findfont", apply = apply}
