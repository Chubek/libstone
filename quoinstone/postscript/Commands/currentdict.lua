-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentdict/index.html sha256=03a55d1e57cfe80036901215a18a85062c2471708355e479d763bd671c89c4f7
{!PSCommand#apply:"currentdict"}
{!PSStack:" -> dict"}
local function apply(vm)
  local s = vm.stack
  if vm.limit and #s >= vm.limit then return nil, "stackoverflow" end
  s[#s + 1] = vm.dictionaries[#vm.dictionaries]
  return true
end
return {name = "currentdict", apply = apply}
