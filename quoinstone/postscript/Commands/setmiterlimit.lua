-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setmiterlimit/index.html sha256=dbb02a742e65d802957875a5c6b27f1d440207335205c5eeab3dfa532d608235
{!PSCommand#apply:"setmiterlimit"}
{!PSStack:"num ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if x < 1 or x - x ~= 0 then return nil, "rangecheck" end
  vm.graphics.current.miterlimit = x
  s[n] = nil
  return true
end
return {name = "setmiterlimit", apply = apply}
