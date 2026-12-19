-- Reference: PostScript Language Reference, third edition, setflat (p. 669-670); guide page absent.
{!PSCommand#apply:"setflat"}
{!PSStack:"num ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local value = s[n]
  if vm.scalar_value then value = vm.scalar_value(value) end
  if type(value) ~= "number" then return nil, "typecheck" end
  vm.graphics.current.flatness = math.max(0.2, math.min(100.0, value * 1.0))
  s[n] = nil
  return true
end
return {name = "setflat", apply = apply}
