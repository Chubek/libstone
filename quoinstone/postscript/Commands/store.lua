-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/store/index.html sha256=511eb6c3a60625df530e318ce784c8b3160fab689fff66cb14c72ce8599ce712
{!PSCommand#apply:"store"}
{!PSStack:"key value ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local key, err = vm.dictionary_key(vm.scalar_value(s[n - 1]))
  if err then return nil, err end
  local d, index
  d, index, err = vm.dictionary_find(key, true)
  if err then return nil, err end
  if not d then d = vm.dictionaries[#vm.dictionaries] end
  local ok
  ok, err = vm.dictionary_put(d, key, s[n])
  if not ok then return nil, err end
  s[n], s[n - 1] = nil, nil
  return true
end
return {name = "store", apply = apply}
