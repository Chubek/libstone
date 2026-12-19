-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/if/index.html sha256=203e9e686bcacd6b57701107ca80d5b43ecc5afd8064f5f4c63c451b737fa53a
{!PSCommand#apply:"if"}
{!PSStack:"bool proc ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local b, p = vm.scalar_value(s[n-1]), s[n]
  if type(b) ~= "boolean" or not vm.is_procedure(p) then return nil, "typecheck" end
  if not vm.composite_can_execute(p) then return nil, "invalidaccess" end
  s[n], s[n-1] = nil, nil
  if b then vm.schedule(p) end
  return true
end
return {name = "if", apply = apply}
