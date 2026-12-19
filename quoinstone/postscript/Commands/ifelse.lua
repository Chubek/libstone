-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/ifelse/index.html sha256=cf96513217603fded196e2e814bbe4239eb23626456502fb55561c3dc71ff013
{!PSCommand#apply:"ifelse"}
{!PSStack:"bool proc1 proc2 ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 3 then return nil, "stackunderflow" end
  local b, a, c = vm.scalar_value(s[n-2]), s[n-1], s[n]
  if type(b) ~= "boolean" or not vm.is_procedure(a) or not vm.is_procedure(c) then return nil, "typecheck" end
  if not vm.composite_can_execute(a) or not vm.composite_can_execute(c) then
    return nil, "invalidaccess"
  end
  s[n], s[n-1], s[n-2] = nil, nil, nil
  if b then vm.schedule(a) else vm.schedule(c) end
  return true
end
return {name = "ifelse", apply = apply}
