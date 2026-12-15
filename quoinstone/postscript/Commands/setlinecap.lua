-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setlinecap/index.html sha256=d12ddae5f35f47d1ef6db5febe1f36bc816f47ed62127dc7149e8d8fc09c05c0
{!PSCommand#apply:"setlinecap"}
{!PSStack:"int ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if math.type(x) ~= "integer" then return nil, "typecheck" end
  if x < 0 or x > 2 then return nil, "rangecheck" end
  vm.graphics.current.linecap = x
  s[n] = nil
  return true
end
return {name = "setlinecap", apply = apply}
