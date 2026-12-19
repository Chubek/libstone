-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/where/index.html sha256=22c435c64bba5e97454d689f1a8b321a44c9d1dfa1b423329127ab1592155408
{!PSCommand#apply:"where"}
{!PSStack:"key -> dict true"}
{!PSStack:"key -> false"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local key, err = vm.dictionary_key(vm.scalar_value(s[n]))
  if err then return nil, err end
  local d, index
  d, index, err = vm.dictionary_find(key, true)
  if err then return nil, err end
  if d then
    if vm.limit and n + 1 > vm.limit then return nil, "stackoverflow" end
    s[n], s[n + 1] = d, true
  else s[n] = false end
  return true
end
return {name = "where", apply = apply}
