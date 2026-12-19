-- Reference: PostScript Language Reference, third edition, setobjectformat (p. 677); guide page absent.
{!PSCommand#apply:"setobjectformat"}
{!PSStack:"int ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local format = vm.scalar_value(s[n])
  if math.type(format) ~= "integer" then return nil, "typecheck" end
  if format < 0 or format > 4 then return nil, "rangecheck" end
  vm.object_format, s[n] = format, nil
  return true
end
return {name = "setobjectformat", apply = apply}
