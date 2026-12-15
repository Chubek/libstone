-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/def/index.html sha256=03252d5e9f41d9392f38feadc472a7ae022382d6f20054a481c02e400977af94
{!PSCommand#apply:"def"}
{!PSStack:"key value ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local key, err = vm.dictionary_key(vm.scalar_value(s[n - 1]))
  if err then return nil, err end
  local ok
  ok, err = vm.dictionary_put(vm.dictionaries[#vm.dictionaries], key, s[n])
  if not ok then return nil, err end
  s[n], s[n - 1] = nil, nil
  return true
end
return {name = "def", apply = apply}
