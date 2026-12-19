-- Reference: PostScript Language Reference, third edition, noaccess (p. 628-629); guide page absent.
{!PSCommand#apply:"noaccess"}
{!PSStack:"array -> array"}
{!PSStack:"packedarray -> packedarray"}
{!PSStack:"dict -> dict"}
{!PSStack:"file -> file"}
{!PSStack:"string -> string"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local value, err = vm.composite_restrict(s[n], "noaccess")
  if not value then return nil, err end
  s[n] = value
  return true
end
return {name = "noaccess", apply = apply}
