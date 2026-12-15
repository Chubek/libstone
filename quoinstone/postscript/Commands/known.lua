-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/known/index.html sha256=03bb72589f27ace7251ff78fb3d854b0aba2f61c527095e384874c63f33a678d
{!PSCommand#apply:"known"}
{!PSStack:"dict key -> bool"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local d = s[n - 1]
  if vm.composite_kind(d) ~= "dict" then return nil, "typecheck" end
  if not d.readable then return nil, "invalidaccess" end
  local key, err = vm.dictionary_key(vm.scalar_value(s[n]))
  if err then return nil, err end
  s[n - 1], s[n] = vm.dictionary_index(d, key) ~= nil, nil
  return true
end
return {name = "known", apply = apply}
