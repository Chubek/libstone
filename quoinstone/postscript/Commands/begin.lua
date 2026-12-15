-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/begin/index.html sha256=43332854ac28c9fc0f077905f0776eba71ce1ccfd3872c4dde901b360474d767
{!PSCommand#apply:"begin"}
{!PSStack:"dict ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local d = s[n]
  if vm.composite_kind(d) ~= "dict" then return nil, "typecheck" end
  if not d.readable then return nil, "invalidaccess" end
  if #vm.dictionaries >= vm.dict_limit then return nil, "dictstackoverflow" end
  vm.dictionaries[#vm.dictionaries + 1] = d
  s[n] = nil
  return true
end
return {name = "begin", apply = apply}
