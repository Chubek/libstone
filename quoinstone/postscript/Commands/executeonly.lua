-- Reference: PostScript Language Reference, third edition, executeonly (p. 584-585); guide page absent.
{!PSCommand#apply:"executeonly"}
{!PSStack:"array -> array"}
{!PSStack:"packedarray -> packedarray"}
{!PSStack:"file -> file"}
{!PSStack:"string -> string"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local value, err = vm.composite_restrict(s[n], "executeonly")
  if not value then return nil, err end
  s[n] = value
  return true
end
return {name = "executeonly", apply = apply}
