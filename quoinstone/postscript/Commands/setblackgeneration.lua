-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setblackgeneration/index.html sha256=8a76803acd2c801796960e652ecafc0e545da09406e02602011587f5bdc2d8e6
{!PSCommand#apply:"setblackgeneration"}
{!PSStack:"proc ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local proc = s[n]
  if not vm.is_procedure(proc) then return nil, "typecheck" end
  vm.graphics.current.black_generation = proc
  s[n] = nil
  return true
end
return {name = "setblackgeneration", apply = apply}
