-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/undefinefont/index.html sha256=c775fd140a85140af3a7465ed348302d5d5bc6cbbfef415819244b9d2cbd9234
{!PSCommand#apply:"undefinefont"}
{!PSStack:"key ->"}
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
  vm.font_resources.remove("Font", key, false)
  if vm.currentglobal then vm.font_resources.remove("Font", key, true) end
  s[n] = nil
  return true
end
return {name = "undefinefont", apply = apply}
