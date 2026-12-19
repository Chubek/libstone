-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/loop/index.html sha256=26f57281adf7eb775b161bde367c4314ba6b91480bac8131cb81c312e11851f1
{!PSCommand#apply:"loop"}
{!PSStack:"proc ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local p = s[n]
  if not vm.is_procedure(p) then return nil, "typecheck" end
  if not vm.composite_can_execute(p) then return nil, "invalidaccess" end
  s[n] = nil
  vm.execution[#vm.execution+1] = {kind = "loop", proc = p}
  return true
end
return {name = "loop", apply = apply}
